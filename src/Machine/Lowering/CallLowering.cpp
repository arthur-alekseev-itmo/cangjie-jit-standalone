#include "CallLowering.h"

#include "JitAssert.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

#include <utility>

namespace {
CHIR::Function& GetDirectCallee(const CHIR::ApplyBase& call) {
    auto* value = call.GetCallee();
    JIT_ASSERT(value && value->IsFunc());
    auto& callee = static_cast<CHIR::Function&>(*value);
    JIT_ASSERT(callee.GetBody() || callee.IsImportedFunc());
    JIT_ASSERT(!callee.IsCFunc() && !callee.GetFuncType()->HasVarArg());
    JIT_ASSERT(call.GetInstantiatedTypeArgs().empty());
    return callee;
}

CallResultKind LowerResult(const LoweredSignature& signature) {
    if (!signature.indirectReturn) {
        return CallResultKind::Direct;
    }
    JIT_ASSERT(signature.params.front().kind == LoweredParamKind::INDIRECT_RETURN);
    if (signature.returnType->IsStruct()) {
        return CallResultKind::StructBuffer;
    }
    JIT_ASSERT(signature.returnType->IsUnit() || signature.returnType->IsNothing());
    return CallResultKind::UnitBuffer;
}

LoweredArgument LowerArgument(TypeRegistry& types, const LoweredParam& param, const CHIR::Value& value) {
    JIT_CHECKED(param.kind == LoweredParamKind::ORIGINAL);
    if (param.abiType.kind != LoweredParamTypeKind::POINTER || TypeUtils::StripRef(param.type)->IsClass()) {
        return &value;
    }
    JIT_CHECKED(param.type->IsStruct() && !param.type->IsGenericRelated());
    const auto& layout = types.Get(param.type);
    JIT_CHECKED(layout.size.has_value());
    JIT_ASSERT(value.GetType() == param.type && (value.IsParameter() || value.IsLocalVar()));
    if (value.IsParameter()) {
        return &value;
    }
    return FrameAddressArgument{&value, *layout.size};
}

bool CanOmitOuterTypeInfo(const CHIR::Function& callee, const CHIR::CustomTypeDef& parent) {
    if (callee.IsImportedFunc() || callee.IsInExtend()) {
        return false;
    }
    const bool isConcreteStruct = parent.IsStruct() && parent.GetGenericTypeParams().empty();
    return isConcreteStruct && (callee.IsConstructor() || callee.IsMemberFunc());
}

TypeInfoArgument LowerTypeInfo(const CHIR::ApplyBase& call, const CHIR::Function& callee, LoweredParamKind kind) {
    const auto* parent = callee.GetParentCustomTypeDef();
    JIT_CHECKED(kind == LoweredParamKind::THIS_TYPE_INFO || (kind == LoweredParamKind::OUTER_TYPE_INFO && parent));
    if (kind == LoweredParamKind::OUTER_TYPE_INFO && CanOmitOuterTypeInfo(callee, *parent)) {
        return {nullptr, &callee};
    }
    const auto* type = kind == LoweredParamKind::THIS_TYPE_INFO ? call.GetThisType() : parent->GetType();
    JIT_CHECKED(type && !type->IsGenericRelated());
    const auto* base = TypeUtils::StripRef(type);
    JIT_CHECKED(base->IsClass() || callee.IsImportedFunc());
    return {base, &callee};
}
} // namespace

CallOperands CallLowering::LowerOperands(
    TypeRegistry& types, LoweredSignature signature, const std::vector<CHIR::Value*>& args
) {
    const auto result = LowerResult(signature);
    const size_t first = signature.indirectReturn ? 1 : 0;
    JIT_ASSERT(first + args.size() <= signature.params.size());
    std::vector<LoweredArgument> arguments;
    arguments.reserve(signature.params.size() - first);
    for (size_t i = 0; i < args.size(); ++i) {
        arguments.push_back(LowerArgument(types, signature.params[first + i], *args[i]));
    }
    return {std::move(signature), std::move(arguments), result};
}

LoweredCall CallLowering::Lower(TypeRegistry& types, const CHIR::ApplyBase& call) {
    auto& callee = GetDirectCallee(call);
    auto operands = LowerOperands(types, LowerSignature(types).Run(callee), call.GetArgs());
    const auto& signature = operands.signature;
    const size_t firstHidden = operands.arguments.size() + (signature.indirectReturn ? 1 : 0);
    for (size_t i = firstHidden; i < signature.params.size(); ++i) {
        operands.arguments.emplace_back(LowerTypeInfo(call, callee, signature.params[i].kind));
    }
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_APPLY
        ? static_cast<const CHIR::TryApply&>(call).GetErrorBlock() : nullptr;
    return {callee, std::move(operands), handler};
}
