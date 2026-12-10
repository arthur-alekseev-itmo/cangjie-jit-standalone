#include "CallEmission.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

bool IsSupportedIndirectReturn(const CHIR::Type* type) {
    return type->IsUnit() || type->IsNothing() || type->IsStruct();
}

bool IsSupportedCallArgument(const LoweredParam& param, TypeRegistry& types) {
    if (param.abiType.kind != LoweredParamTypeKind::POINTER) {
        return true;
    }
    if (TypeUtils::StripRef(param.type)->IsClass()) {
        return true;
    }
    const bool isConcreteStruct = param.type->IsStruct() && !param.type->IsGenericRelated();
    return isConcreteStruct && types.Get(param.type).size.has_value();
}

void ValidateSignature(TypeRegistry& types, const LoweredSignature& signature, size_t argument_count) {
    JIT_ASSERT(!signature.indirectReturn || IsSupportedIndirectReturn(signature.returnType));
    const size_t first_arg = signature.indirectReturn ? 1 : 0;
    JIT_ASSERT(argument_count + first_arg <= signature.params.size());
    for (size_t i = first_arg; i < first_arg + argument_count; ++i) {
        const auto& param = signature.params[i];
        JIT_CHECKED(param.kind == LoweredParamKind::ORIGINAL);
        JIT_CHECKED(IsSupportedCallArgument(param, types));
    }
}

size_t OutgoingStackSize(const LoweredSignature& signature, const ArgPlacement& argPlacement) {
    return argPlacement.stackSize + ((signature.returnType->IsUnit() || signature.returnType->IsNothing()) ? 16 : 0);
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

void PrepareArguments(
    FunctionContext* context,
    const std::vector<CHIR::Value*>& args,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement,
    std::optional<LowValID> struct_result
) {
    auto& assembler = context->codegen.assembler;
    const auto stack_size = OutgoingStackSize(signature, argPlacement);
    if (stack_size) {
        assembler.sub(x86::rsp, stack_size);
    }
    const size_t first_arg = signature.indirectReturn ? 1 : 0;
    if (signature.indirectReturn) {
        JIT_ASSERT(signature.params.front().kind == LoweredParamKind::INDIRECT_RETURN);
        if (struct_result) {
            PrepareStructResult(context, *struct_result, signature.returnType);
        } else {
            assembler.lea(x86::rdi, x86::ptr(x86::rsp, static_cast<int32_t>(argPlacement.stackSize)));
        }
    }
    for (size_t i = 0; i < args.size(); ++i) {
        const auto& param = signature.params[first_arg + i];
        const auto* arg = args[i];
        const auto& from = context->placement.GetLocation(arg);
        const auto to = CallEmission::OutgoingLocation(argPlacement.parameterLocations[first_arg + i]);
        if (param.type->IsStruct()) {
            JIT_ASSERT(arg->GetType() == param.type && (arg->IsParameter() || arg->IsLocalVar()));
            if (!arg->IsParameter()) {
                MemoryUtils::MoveFrameAddress(context, from, to, *context->global->types.Get(param.type).size, SCRATCH);
                continue;
            }
        }
        const auto width = SystemVCallingConvention::GetOperandWidth(param.abiType.bitWidth);
        MemoryUtils::Move(context, from, to, width, SCRATCH);
    }
}

void EmitCall(
    FunctionContext* context,
    CHIR::Expression* instruction,
    const x86::Gp& target,
    std::optional<LowValID> struct_result,
    const CHIR::Block* handler
) {
    auto& assembler = context->codegen.assembler;
    const auto begin = assembler.offset();
    assembler.call(target);
    ExceptionEmission::RecordCall(*context, begin, handler);
    SafepointRecorder::Record(context, instruction, struct_result);
}

void CompleteCall(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement
) {
    if (const auto stack_size = OutgoingStackSize(signature, argPlacement)) {
        context->codegen.assembler.add(x86::rsp, stack_size);
    }
    if (!argPlacement.returnLocation || instruction.defs.empty()) {
        return;
    }
    JIT_ASSERT(instruction.defs.size() == 1);
    const auto width = SystemVCallingConvention::GetOperandWidth(signature.directReturnType->bitWidth);
    const auto id = context->numeration->GetBodyId(instruction.defs.front());
    MemoryUtils::Move(context, *argPlacement.returnLocation, context->placement.GetLocation(id), width, SCRATCH);
}
}  // namespace

namespace CallEmission {

Location OutgoingLocation(const Location& location) {
    if (const auto* stack = location.AsIncomingStack()) {
        return Location::Stack(stack->index * sizeof(uint64_t), Location::StackBase::Rsp);
    }
    return location;
}

std::optional<LowValID> PrepareCall(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const std::vector<CHIR::Value*>& args,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement
) {
    ValidateSignature(context->global->types, signature, args.size());
    std::optional<LowValID> result;
    if (signature.returnType->IsStruct()) {
        JIT_ASSERT(instruction.defs.size() == 1);
        JIT_ASSERT(instruction.instruction->GetResult()->GetType() == signature.returnType);
        result = context->numeration->GetBodyId(instruction.defs.front());
    }
    PrepareArguments(
        context,
        args,
        signature,
        argPlacement,
        result
    );
    return result;
}

void FinishCall(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement,
    const x86::Gp& target,
    std::optional<LowValID> structResult,
    const CHIR::Block* handler
) {
    EmitCall(
        context,
        instruction.instruction,
        target,
        structResult,
        handler
    );
    CompleteCall(
        context,
        instruction,
        signature,
        argPlacement
    );
}

}  // namespace CallEmission
