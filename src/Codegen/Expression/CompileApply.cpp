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
    JIT_ASSERT(callee_value && callee_value->IsFunc());
    auto* callee = static_cast<CHIR::Function*>(callee_value);
    JIT_ASSERT((callee->GetBody() || callee->IsImportedFunc()) && !callee->IsCFunc() &&
        !callee->GetFuncType()->HasVarArg() && call.GetInstantiatedTypeArgs().empty());
    return callee;
}

CodeAddress ResolveTarget(GlobalContext& global, CHIR::Function* callee) {
    if (callee->IsImportedFunc()) {
        return global.runtime.GetPackageLoader().Resolve(callee->GetPackageName(), callee->GetIdentifierWithoutPrefix());
    }
    return global.functions.Request(global, callee);
}

void ValidateSignature(const LoweredSignature& signature, size_t argument_count) {
    JIT_ASSERT((!signature.indirectReturn || signature.returnType->IsUnit() || signature.returnType->IsStruct()) &&
        (!signature.directReturnType || signature.directReturnType->kind != LoweredParamTypeKind::POINTER));
    const size_t first_arg = signature.indirectReturn ? 1 : 0;
    JIT_ASSERT(argument_count + first_arg == signature.params.size());
    for (size_t i = first_arg; i < signature.params.size(); ++i) {
        const auto& param = signature.params[i];
        JIT_ASSERT(param.kind == LoweredParamKind::ORIGINAL && param.abiType.kind != LoweredParamTypeKind::POINTER);
    }
}

size_t OutgoingStackSize(const LoweredSignature& signature, const ArgPlacement& abi) {
    return abi.stackSize + (signature.returnType->IsUnit() ? 16 : 0);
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
    const ArgPlacement& abi,
    std::optional<LowValID> struct_result
) {
    auto& assembler = context->codegen.assembler;
    const auto stack_size = OutgoingStackSize(signature, abi);
    if (stack_size) {
        assembler.sub(x86::rsp, stack_size);
    }
    const size_t first_arg = signature.indirectReturn ? 1 : 0;
    if (signature.indirectReturn) {
        JIT_ASSERT(signature.params.front().kind == LoweredParamKind::INDIRECT_RETURN);
        if (struct_result) {
            PrepareStructResult(context, *struct_result, signature.returnType);
        } else {
            assembler.lea(x86::rdi, x86::ptr(x86::rsp, static_cast<int32_t>(abi.stackSize)));
        }
    }
    for (size_t i = 0; i < args.size(); ++i) {
        const auto width = SystemVCallingConvention::GetOperandWidth(signature.params[first_arg + i].abiType.bitWidth);
        MemoryUtils::Move(
            context,
            context->placement.GetLocation(args[i]),
            OutgoingLocation(abi.parameterLocations[first_arg + i]),
            width,
            SCRATCH
        );
    }
}

void EmitCall(
    FunctionContext* context,
    CHIR::Expression* instruction,
    CodeAddress target,
    std::optional<LowValID> struct_result
) {
    auto& assembler = context->codegen.assembler;
    assembler.mov(x86::r11, target);
    assembler.call(x86::r11);
    SafepointRecorder::Record(context, instruction, struct_result);
}

void CompleteCall(FunctionContext* context, const LoweredInstruction& apply, const LoweredSignature& signature,
    const ArgPlacement& abi) {
    if (const auto stack_size = OutgoingStackSize(signature, abi)) {
        context->codegen.assembler.add(x86::rsp, stack_size);
    }
    if (!abi.returnLocation || apply.defs.empty()) {
        return;
    }
    JIT_ASSERT(apply.defs.size() == 1);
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
    std::optional<LowValID> struct_result;
    if (signature.returnType->IsStruct()) {
        JIT_ASSERT(apply->defs.size() == 1 && call.GetResult()->GetType() == signature.returnType);
        struct_result = context->numeration->GetBodyId(apply->defs.front());
    }
    const auto target = ResolveTarget(*context->global, callee);

    PrepareArguments(context, args, signature, abi, struct_result);
    EmitCall(context, apply->instruction, target, struct_result);
    CompleteCall(context, *apply, signature, abi);
}
