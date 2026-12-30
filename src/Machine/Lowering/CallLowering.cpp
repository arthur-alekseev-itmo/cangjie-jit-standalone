#include "CallLowering.h"

#include "JitAssert.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

#include <stdexcept>
#include <utility>

namespace {
CHIR::Function& GetDirectCallee(const CHIR::ApplyBase& call) {
    auto* value = call.GetCallee();
    JIT_ASSERT(value && value->IsFunc());
    auto& callee = static_cast<CHIR::Function&>(*value);
    JIT_ASSERT(callee.GetBody() || callee.IsImportedFunc());
    JIT_ASSERT(!callee.IsCFunc() && !callee.GetFuncType()->HasVarArg());
    JIT_CHECKED(call.GetInstantiatedTypeArgs().size() == callee.GetGenericTypeParams().size());
    return callee;
}

const CHIR::ClassType* RequireClassInstantiation(const CHIR::Type* type) {
    const auto* classType = TypeUtils::AsClassType(type);
    if (!classType || classType->IsGenericRelated()) {
        throw std::invalid_argument("unsupported JIT generic type argument: " + type->ToString());
    }
    return classType;
}

CallResultKind LowerResult(const LoweredSignature& signature, const CHIR::Type* resultType) {
    if (!signature.indirectReturn) {
        return CallResultKind::Direct;
    }
    JIT_ASSERT(signature.params.front().kind == LoweredParamKind::INDIRECT_RETURN);
    if (signature.returnType->IsUnit() || signature.returnType->IsNothing()) {
        return CallResultKind::UnitBuffer;
    }
    JIT_ASSERT(resultType);
    if (signature.returnType->IsGeneric()) {
        RequireClassInstantiation(resultType);
        return CallResultKind::ValueBuffer;
    }
    if (signature.returnType->IsStruct() && !signature.returnType->IsGenericRelated()) {
        JIT_ASSERT(resultType == signature.returnType);
        return CallResultKind::ValueBuffer;
    }
    throw std::invalid_argument("unsupported JIT indirect call result: " + signature.returnType->ToString());
}

LoweredArgument LowerStructArgument(TypeRegistry& types, const CHIR::Type* type, const CHIR::Value& value) {
    JIT_CHECKED(type->IsStruct() && !type->IsGenericRelated());
    JIT_ASSERT(value.GetType() == type && (value.IsParameter() || value.IsLocalVar()));
    const auto& layout = types.Get(type);
    JIT_CHECKED(layout.size.has_value());
    if (value.IsParameter()) {
        return &value;
    }
    return FrameAddressArgument{&value, *layout.size};
}

LoweredArgument LowerArgument(TypeRegistry& types, const LoweredParam& param, const CHIR::Value& value) {
    JIT_CHECKED(param.kind == LoweredParamKind::ORIGINAL);
    if (param.abiType.kind != LoweredParamTypeKind::POINTER || TypeUtils::StripRef(param.type)->IsClass()) {
        return &value;
    }
    if (!param.type->IsGeneric()) {
        return LowerStructArgument(types, param.type, value);
    }
    if (!TypeUtils::StripRef(value.GetType())->IsReferenceType()) {
        throw std::invalid_argument("unsupported JIT generic argument: " + value.GetType()->ToString());
    }
    return &value;
}

bool CanOmitOuterTypeInfo(const CHIR::Function& callee, const CHIR::CustomTypeDef& parent) {
    if (callee.IsImportedFunc() || callee.IsInExtend()) {
        return false;
    }
    const bool isConcreteStruct = parent.IsStruct() && parent.GetGenericTypeParams().empty();
    return isConcreteStruct && (callee.IsConstructor() || callee.IsMemberFunc());
}

TypeInfoArgument LowerMemberTypeInfo(const CHIR::Function& callee, const CHIR::Type* type) {
    JIT_CHECKED(type && !type->IsGenericRelated());
    const auto* base = TypeUtils::StripRef(type);
    JIT_CHECKED(base->IsClass() || callee.IsImportedFunc());
    return {base, &callee};
}

TypeInfoArgument LowerTypeInfo(const CHIR::ApplyBase& call, const CHIR::Function& callee, const LoweredParam& param) {
    switch (param.kind) {
        case LoweredParamKind::GENERIC_TYPE_INFO: {
            const auto* type = call.GetInstantiatedTypeArgs()[param.index];
            return {RequireClassInstantiation(type), &callee};
        }
        case LoweredParamKind::OUTER_TYPE_INFO: {
            const auto* parent = callee.GetParentCustomTypeDef();
            JIT_ASSERT(parent);
            if (CanOmitOuterTypeInfo(callee, *parent)) {
                return {nullptr, &callee};
            }
            return LowerMemberTypeInfo(callee, parent->GetType());
        }
        case LoweredParamKind::THIS_TYPE_INFO:
            return LowerMemberTypeInfo(callee, call.GetThisType());
        default:
            JIT_FAIL("expected a hidden type information parameter");
    }
}
} // namespace

CallOperands CallLowering::LowerOperands(TypeRegistry& types, LoweredSignature signature, const CHIR::FuncCall& call) {
    const auto result = LowerResult(signature, call.GetResultType());
    const auto args = call.GetArgs();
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
    auto operands = LowerOperands(types, LowerSignature(types).Run(callee), call);
    const auto& signature = operands.signature;
    const size_t firstHidden = operands.arguments.size() + (signature.indirectReturn ? 1 : 0);
    for (size_t i = firstHidden; i < signature.params.size(); ++i) {
        operands.arguments.emplace_back(LowerTypeInfo(call, callee, signature.params[i]));
    }
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_APPLY
        ? static_cast<const CHIR::TryApply&>(call).GetErrorBlock() : nullptr;
    return {callee, std::move(operands), handler};
}
