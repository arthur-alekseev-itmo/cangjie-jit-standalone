#include "CompileApply.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

Location OutgoingLocation(const Location& location) {
    if (const auto* stack = location.AsIncomingStack()) {
        return Location::Stack(stack->index * sizeof(uint64_t), Location::StackBase::Rsp);
    }
    return location;
}

CHIR::Function* GetDirectCallee(const CHIR::Apply& call) {
    auto* callee_value = call.GetCallee();
    JIT_CHECKED(callee_value && callee_value->IsFunc());
    auto* callee = static_cast<CHIR::Function*>(callee_value);
    JIT_CHECKED(callee->GetBody() && !callee->IsImportedFunc() && !callee->IsCFunc() &&
        !callee->GetFuncType()->HasVarArg() && call.GetInstantiatedTypeArgs().empty());
    return callee;
}

void ValidateSignature(const LoweredSignature& signature, size_t argument_count) {
    JIT_CHECKED(!signature.indirectReturn &&
        (!signature.directReturnType || signature.directReturnType->kind != LoweredParamTypeKind::POINTER));
    JIT_CHECKED(argument_count == signature.params.size());
    for (const auto& param : signature.params) {
        JIT_CHECKED(param.kind == LoweredParamKind::ORIGINAL && param.abiType.kind != LoweredParamTypeKind::POINTER);
    }
}

void PrepareArguments(
    FunctionContext* context,
    const std::vector<CHIR::Value*>& args,
    const LoweredSignature& signature,
    const ArgPlacement& abi
) {
    auto& assembler = context->codegen.assembler;
    if (abi.stackSize) {
        assembler.sub(x86::rsp, abi.stackSize);
    }
    for (size_t i = 0; i < args.size(); ++i) {
        const auto width = SystemVCallingConvention::GetOperandWidth(signature.params[i].abiType.bitWidth);
        MemoryUtils::Move(
            context,
            context->placement.GetLocation(args[i]),
            OutgoingLocation(abi.parameterLocations[i]),
            width,
            SCRATCH
        );
    }
}

void EmitCall(FunctionContext* context, CHIR::Expression* instruction, CodeAddress target) {
    auto& assembler = context->codegen.assembler;
    assembler.mov(x86::r11, target);
    assembler.call(x86::r11);
    SafepointRecorder::Record(context, instruction);
}

void CompleteCall(FunctionContext* context, const LoweredInstruction& apply, const LoweredSignature& signature,
    const ArgPlacement& abi) {
    if (abi.stackSize) {
        context->codegen.assembler.add(x86::rsp, abi.stackSize);
    }
    if (!abi.returnLocation || apply.defs.empty()) {
        return;
    }
    JIT_CHECKED(apply.defs.size() == 1);
    const auto width = SystemVCallingConvention::GetOperandWidth(signature.directReturnType->bitWidth);
    const auto id = context->numeration->GetBodyId(apply.defs.front());
    MemoryUtils::Move(context, *abi.returnLocation, context->placement.GetLocation(id), width, SCRATCH);
}
} // namespace

void CompileApply::Compile(FunctionContext* context, LoweredInstruction* apply) {
    const auto& call = static_cast<const CHIR::Apply&>(*apply->instruction);
    auto* callee = GetDirectCallee(call);
    const auto signature = LowerSignature(context->global->types).Run(*callee);
    const auto args = call.GetArgs();
    ValidateSignature(signature, args.size());
    const auto abi = SystemVCallingConvention::GetPlacement(signature);
    const auto target = context->global->functions.Request(*context->global, callee);

    PrepareArguments(context, args, signature, abi);
    EmitCall(context, apply->instruction, target);
    CompleteCall(context, *apply, signature, abi);
}
