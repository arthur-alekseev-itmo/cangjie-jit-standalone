#include "CompileApply.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

Location OutgoingLocation(const Location& location) {
    if (const auto* stack = location.AsIncomingStack()) {
        return Location::Stack(stack->index * sizeof(uint64_t), Location::StackBase::Rsp);
    }
    return location;
}

CHIR::Function* GetDirectCallee(const CHIR::ApplyBase& call) {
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

void ValidateSignature(TypeRegistry& types, const LoweredSignature& signature, size_t argument_count) {
    JIT_ASSERT(!signature.indirectReturn || signature.returnType->IsUnit() || signature.returnType->IsNothing() ||
        signature.returnType->IsStruct());
    const size_t first_arg = signature.indirectReturn ? 1 : 0;
    JIT_ASSERT(argument_count + first_arg <= signature.params.size());
    for (size_t i = first_arg; i < first_arg + argument_count; ++i) {
        const auto& param = signature.params[i];
        JIT_CHECKED(param.kind == LoweredParamKind::ORIGINAL &&
            (param.abiType.kind != LoweredParamTypeKind::POINTER || TypeUtils::StripRef(param.type)->IsClass() ||
                (param.type->IsStruct() && !param.type->IsGenericRelated() && types.Get(param.type).size.has_value())));
    }
}

size_t OutgoingStackSize(const LoweredSignature& signature, const ArgPlacement& abi) {
    return abi.stackSize + ((signature.returnType->IsUnit() || signature.returnType->IsNothing()) ? 16 : 0);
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
        const auto& param = signature.params[first_arg + i];
        const auto* arg = args[i];
        const auto& from = context->placement.GetLocation(arg);
        const auto to = OutgoingLocation(abi.parameterLocations[first_arg + i]);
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
    CodeAddress target,
    std::optional<LowValID> struct_result,
    const CHIR::Block* handler
) {
    auto& assembler = context->codegen.assembler;
    assembler.mov(x86::r11, target);
    const auto begin = assembler.offset();
    assembler.call(x86::r11);
    ExceptionEmission::RecordCall(*context, begin, handler);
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
    const auto& call = static_cast<const CHIR::ApplyBase&>(*apply->instruction);
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_APPLY
        ? static_cast<const CHIR::TryApply&>(call).GetErrorBlock() : nullptr;
    auto* callee = GetDirectCallee(call);
    const auto signature = LowerSignature(context->global->types).Run(*callee);
    const auto args = call.GetArgs();
    ValidateSignature(context->global->types, signature, args.size());
    const auto abi = SystemVCallingConvention::GetPlacement(signature);
    std::optional<LowValID> struct_result;
    if (signature.returnType->IsStruct()) {
        JIT_ASSERT(apply->defs.size() == 1 && call.GetResult()->GetType() == signature.returnType);
        struct_result = context->numeration->GetBodyId(apply->defs.front());
    }
    const auto target = ResolveTarget(*context->global, callee);

    PrepareArguments(context, args, signature, abi, struct_result);
    const auto first_hidden = args.size() + (signature.indirectReturn ? 1 : 0);
    for (auto i = first_hidden; i < signature.params.size(); ++i) {
        const auto kind = signature.params[i].kind;
        const auto* parent = callee->GetParentCustomTypeDef();
        JIT_CHECKED(kind == LoweredParamKind::THIS_TYPE_INFO || (kind == LoweredParamKind::OUTER_TYPE_INFO && parent));
        const auto* type = kind == LoweredParamKind::THIS_TYPE_INFO ? call.GetThisType() : parent->GetType();
        const bool dead_outer = kind == LoweredParamKind::OUTER_TYPE_INFO &&
            !callee->IsImportedFunc() && !callee->IsInExtend() && parent->IsStruct() &&
            parent->GetGenericTypeParams().empty() && (callee->IsConstructor() || callee->IsMemberFunc());
        MapleRuntime::TypeInfo* info = nullptr;
        if (!dead_outer) {
            JIT_CHECKED(type && !type->IsGenericRelated());
            type = TypeUtils::StripRef(type);
            auto& runtime = context->global->runtime;
            if (type->IsClass()) {
                info = runtime.ResolveClass(static_cast<const CHIR::ClassType&>(*type));
            } else {
                JIT_CHECKED(callee->IsImportedFunc());
                info = runtime.GetPackageLoader().ResolveType(callee->GetPackageName(), *type);
            }
        }
        MemoryUtils::MoveImmediate(context, reinterpret_cast<uintptr_t>(info),
            OutgoingLocation(abi.parameterLocations[i]), OperandWidth::QWORD, SCRATCH);
    }
    EmitCall(context, apply->instruction, target, struct_result, handler);
    CompleteCall(context, *apply, signature, abi);
}
