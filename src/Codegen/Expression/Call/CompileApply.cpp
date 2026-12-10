#include "CompileApply.h"

#include "CallEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

CHIR::Function* GetDirectCallee(const CHIR::ApplyBase& call) {
    auto* callee_value = call.GetCallee();
    JIT_ASSERT(callee_value && callee_value->IsFunc());
    auto* callee = static_cast<CHIR::Function*>(callee_value);
    JIT_ASSERT(callee->GetBody() || callee->IsImportedFunc());
    JIT_ASSERT(!callee->IsCFunc() && !callee->GetFuncType()->HasVarArg());
    JIT_ASSERT(call.GetInstantiatedTypeArgs().empty());
    return callee;
}

CodeAddress ResolveTarget(
    GlobalContext& global,
    CHIR::Function* callee
) {
    if (callee->IsImportedFunc()) {
        return global.runtime.GetPackageLoader().Resolve(
            callee->GetPackageName(),
            callee->GetIdentifierWithoutPrefix()
        );
    }
    return global.functions.Request(global, callee);
}

bool CanOmitOuterTypeInfo(
    const CHIR::Function& callee,
    const CHIR::CustomTypeDef& parent
) {
    if (callee.IsImportedFunc() || callee.IsInExtend()) {
        return false;
    }
    const bool isConcreteStruct = parent.IsStruct() && parent.GetGenericTypeParams().empty();
    const bool isInstanceFunction = callee.IsConstructor() || callee.IsMemberFunc();
    return isConcreteStruct && isInstanceFunction;
}

} // namespace

void CompileApply::Compile(
    FunctionContext* context,
    LoweredInstruction* apply
) {
    const auto& call = static_cast<const CHIR::ApplyBase&>(*apply->instruction);
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_APPLY
        ? static_cast<const CHIR::TryApply&>(call).GetErrorBlock() : nullptr;
    auto* callee = GetDirectCallee(call);
    const auto signature = LowerSignature(context->global->types).Run(*callee);
    const auto args = call.GetArgs();
    const auto argPlacement = SystemVCallingConvention::GetPlacement(signature);
    const auto target = ResolveTarget(*context->global, callee);

    const auto struct_result = CallEmission::PrepareCall(
        context,
        *apply,
        args,
        signature,
        argPlacement
    );
    const auto first_hidden = args.size() + (signature.indirectReturn ? 1 : 0);
    for (auto i = first_hidden; i < signature.params.size(); ++i) {
        const auto kind = signature.params[i].kind;
        const auto* parent = callee->GetParentCustomTypeDef();
        JIT_CHECKED(kind == LoweredParamKind::THIS_TYPE_INFO || (kind == LoweredParamKind::OUTER_TYPE_INFO && parent));
        const auto* type = kind == LoweredParamKind::THIS_TYPE_INFO ? call.GetThisType() : parent->GetType();
        const bool dead_outer = kind == LoweredParamKind::OUTER_TYPE_INFO && CanOmitOuterTypeInfo(*callee, *parent);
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
        MemoryUtils::MoveImmediate(
            context,
            reinterpret_cast<uintptr_t>(info),
            CallEmission::OutgoingLocation(argPlacement.parameterLocations[i]),
            OperandWidth::QWORD,
            SCRATCH
        );
    }
    context->codegen.assembler.mov(x86::r11, target);
    CallEmission::FinishCall(
        context,
        *apply,
        signature,
        argPlacement,
        x86::r11,
        struct_result,
        handler
    );
}
