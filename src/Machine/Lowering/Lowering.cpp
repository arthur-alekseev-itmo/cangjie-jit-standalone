#include "Lowering.h"

#include "JitAssert.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Annotation.h"
#include "cangjie/CHIR/IR/Type/Type.h"
#include "cangjie/CHIR/IR/Value/Value.h"

namespace {
constexpr uint32_t POINTER_BITS = 64;

LoweredType PointerType() {
    return LoweredType {
        .kind = LoweredParamTypeKind::POINTER, 
        .bitWidth = POINTER_BITS
    };
}

bool HasBasePointer(const CHIR::Type* type) {
    if (!type->IsRef()) {
        return false;
    }
    auto base = TypeUtils::StripRef(type);
    return base->IsStruct() || base->IsTuple();
}

LoweredType ScalarType(const CHIR::Type* type) {
    if (type->IsRef() || type->IsClass() || type->IsRawArray() || type->IsBox()) {
        return PointerType();
    }
    if (type->IsCPointer() || type->IsCString() || type->IsGeneric() || type->IsFunc()) {
        return PointerType();
    }
    const auto width = TypeUtils::TypeWidth(type);
    JIT_ASSERT(width != 0);
    const auto typeKind = TypeUtils::IsFloatingRepresentation(type)
        ? LoweredParamTypeKind::FLOAT
        : LoweredParamTypeKind::INTEGER;
    return LoweredType {
        .kind = typeKind,
        .bitWidth = static_cast<uint32_t>(type->IsBoolean() ? 1 : width)
    };
}

bool IsIndirectReturn(const CHIR::Type* type, TypeRegistry& types) {
    const auto& layout = types.Get(type);
    if (!layout.size.has_value()) {
        return true;
    }
    return type->IsStruct() || type->IsTuple() || type->IsVArray() || type->IsUnit() || type->IsNothing();
}

LoweredType ParameterType(const CHIR::Type* type, TypeRegistry& types) {
    const auto& layout = types.Get(type);
    if (!layout.size.has_value() && !type->IsGeneric()) {
        return PointerType();
    }
    if (HasBasePointer(type) || type->IsStruct() || type->IsTuple() || type->IsVArray()) {
        return PointerType();
    }
    return ScalarType(type);
}

void AppendParameter(LoweredParams& params, const CHIR::Parameter* parameter, const CHIR::Type* type,
    size_t index, TypeRegistry& types) {
    params.push_back(LoweredParam {
        .kind = LoweredParamKind::ORIGINAL,
        .param = parameter,
        .type = type,
        .abiType = ParameterType(type, types),
        .index = index
    });

    if (!HasBasePointer(type)) {
        return;
    }
    
    params.push_back({
        .kind = LoweredParamKind::BASE_POINTER, 
        .param = parameter,
        .type = type,
        .abiType = PointerType(),
        .index = index
    });
}

void AppendTypeInfos(LoweredParams& params, const CHIR::Function& function) {
    const auto& generics = function.GetGenericTypeParams();
    for (size_t i = 0; i < generics.size(); ++i) {
        params.push_back(LoweredParam {
            .kind = LoweredParamKind::GENERIC_TYPE_INFO,
            .param = nullptr,
            .type = generics[i],
            .abiType = PointerType(),
            .index = i
        });
    }
    if (function.GetParentCustomTypeDef()) {
        params.push_back(LoweredParam {
            .kind = LoweredParamKind::OUTER_TYPE_INFO,
            .param = nullptr,
            .type = nullptr, 
            .abiType = PointerType(),
            .index = 0
        });
    }
    if (function.TestAttr(CHIR::Attribute::STATIC)) {
        params.push_back(LoweredParam {
            .kind = LoweredParamKind::THIS_TYPE_INFO,
            .param = nullptr,
            .type = nullptr,
            .abiType = PointerType(),
            .index = 0
        });
    }
}

CHIR::FuncType* GetFuncType(const CHIR::Function& function) {
    auto overrideType = function.Get<CHIR::OverrideSrcFuncType>();
    if (overrideType) {
        return overrideType;
    }
    return function.GetFuncType();
}
} // namespace

LoweredSignature LowerSignature::Run(const CHIR::Function& function) { return Run(*GetFuncType(function), &function); }

LoweredSignature LowerSignature::RunVirtual(const CHIR::FuncType& methodType) { return Run(methodType, nullptr); }

LoweredSignature LowerSignature::Run(const CHIR::FuncType& funcType, const CHIR::Function* function) {
    JIT_ASSERT(!funcType.IsCFunc());
    auto returnType = funcType.GetReturnType();
    const bool indirect = !returnType->IsVoid() && IsIndirectReturn(returnType, types);
    LoweredSignature result {
        .params = {},
        .returnType = returnType,
        .directReturnType = std::nullopt,
        .indirectReturn = indirect,
    };
    if (indirect) {
        result.params.push_back(LoweredParam {
            .kind = LoweredParamKind::INDIRECT_RETURN,
            .param = nullptr, 
            .type = returnType,
            .abiType = PointerType(),
            .index = 0
        });
    } else if (!returnType->IsVoid()) {
        result.directReturnType = ScalarType(returnType);
    }
    const auto parameterTypes = funcType.GetParamTypes();
    const auto parameterCount = function ? function->GetParams().size() : parameterTypes.size();
    for (size_t i = 0; i < parameterCount; ++i) {
        AppendParameter(result.params, function ? function->GetParams()[i] : nullptr, parameterTypes[i], i, types);
    }
    if (function) {
        AppendTypeInfos(result.params, *function);
    } else {
        result.params.push_back({LoweredParamKind::OUTER_TYPE_INFO, nullptr, nullptr, PointerType(), 0});
    }
    return result;
}
