#include "CallEmission.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

#include <utility>

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

MapleRuntime::TypeInfo* ResolveTypeInfo(CangjieRuntime& runtime, const TypeInfoArgument& argument) {
    if (!argument.type) {
        return nullptr;
    }
    if (argument.type->IsClass()) {
        return runtime.ResolveClass(static_cast<const CHIR::ClassType&>(*argument.type));
    }
    return runtime.GetPackageLoader().ResolveType(argument.callee->GetPackageName(), *argument.type);
}

void MoveArgument(
    FunctionContext* context,
    const LoweredArgument& argument,
    const LoweredType& abiType,
    const Location& to
) {
    if (const auto* address = std::get_if<FrameAddressArgument>(&argument)) {
        const auto& from = context->placement.GetLocation(address->value);
        MemoryUtils::MoveFrameAddress(context, from, to, address->size, SCRATCH);
        return;
    }
    if (const auto* typeInfo = std::get_if<TypeInfoArgument>(&argument)) {
        const auto info = reinterpret_cast<uintptr_t>(ResolveTypeInfo(context->global->runtime, *typeInfo));
        MemoryUtils::MoveImmediate(context, info, to, OperandWidth::QWORD, SCRATCH);
        return;
    }
    const auto& from = context->placement.GetLocation(std::get<const CHIR::Value*>(argument));
    const auto width = SystemVCallingConvention::GetOperandWidth(abiType.bitWidth);
    MemoryUtils::Move(context, from, to, width, SCRATCH);
}

void MoveArguments(FunctionContext* context, const CallOperands& operands, const ArgPlacement& placement) {
    const size_t first = operands.signature.indirectReturn ? 1 : 0;
    for (size_t i = 0; i < operands.arguments.size(); ++i) {
        const auto& param = operands.signature.params[first + i];
        const auto to = CallEmission::OutgoingLocation(placement.parameterLocations[first + i]);
        MoveArgument(context, operands.arguments[i], param.abiType, to);
    }
}

void PrepareStructResult(FunctionContext* context, LowValID result, const CHIR::Type* type) {
    auto& assembler = context->codegen.assembler;
    const auto& layout = context->global->types.Get(type);
    JIT_ASSERT(layout.size && layout.alignment);
    const auto& location = context->placement.GetLocation(result);
    for (auto leaf : layout.referenceOffsets) {
        assembler.mov(x86::qword_ptr(x86::rbp, MemoryUtils::FrameDisplacement(location, *layout.size, leaf)), 0);
    }
    assembler.lea(x86::rdi, x86::ptr(x86::rbp, MemoryUtils::FrameDisplacement(location, *layout.size)));
}

std::optional<LowValID> PrepareResult(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const CallOperands& operands,
    const ArgPlacement& placement
) {
    if (operands.result == CallResultKind::Direct) {
        return std::nullopt;
    }
    if (operands.result == CallResultKind::UnitBuffer) {
        context->codegen.assembler.lea(x86::rdi, x86::ptr(x86::rsp, static_cast<int32_t>(placement.stackSize)));
        return std::nullopt;
    }
    JIT_ASSERT(instruction.defs.size() == 1);
    JIT_ASSERT(instruction.instruction->GetResult()->GetType() == operands.signature.returnType);
    const auto result = context->numeration->GetBodyId(instruction.defs.front());
    PrepareStructResult(context, result, operands.signature.returnType);
    return result;
}

void CollectResult(FunctionContext* context, const CallEmission::PreparedCall& call) {
    const auto& from = call.placement.returnLocation;
    if (!from || call.instruction.defs.empty()) {
        return;
    }
    JIT_ASSERT(call.instruction.defs.size() == 1);
    const auto id = context->numeration->GetBodyId(call.instruction.defs.front());
    const auto* gp = from->AsGpRegister();
    const auto width = gp ? gp->width : from->AsSimdRegister()->width;
    MemoryUtils::Move(context, *from, context->placement.GetLocation(id), width, SCRATCH);
}
}  // namespace

namespace CallEmission {

Location OutgoingLocation(const Location& location) {
    if (const auto* stack = location.AsIncomingStack()) {
        return Location::Stack(stack->index * sizeof(uint64_t), Location::StackBase::Rsp);
    }
    return location;
}

PreparedCall PrepareCall(FunctionContext* context, const LoweredInstruction& instruction, const CallOperands& operands) {
    auto placement = SystemVCallingConvention::GetPlacement(operands.signature);
    const auto stackSize = placement.stackSize + (operands.result == CallResultKind::UnitBuffer ? 16 : 0);
    if (stackSize) {
        context->codegen.assembler.sub(x86::rsp, stackSize);
    }
    const auto structResult = PrepareResult(context, instruction, operands, placement);
    MoveArguments(context, operands, placement);
    return {instruction, std::move(placement), stackSize, structResult};
}

void FinishCall(
    FunctionContext* context,
    const PreparedCall& call,
    const x86::Gp& target,
    const CHIR::Block* handler
) {
    auto& assembler = context->codegen.assembler;
    const auto begin = assembler.offset();
    assembler.call(target);
    ExceptionEmission::RecordCall(*context, begin, handler);
    SafepointRecorder::Record(context, call.instruction.instruction, call.structResult);
    if (call.stackSize) {
        assembler.add(x86::rsp, call.stackSize);
    }
    CollectResult(context, call);
}

}  // namespace CallEmission
