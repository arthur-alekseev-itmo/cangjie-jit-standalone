#include "TypeUtils.h"
#include "JitAssert.h"

const CHIR::Type* TypeUtils::StripRefs(const CHIR::Type* type) noexcept {
    const auto* current = type;
    while (current->IsRef()) {
        current = static_cast<const CHIR::RefType*>(current)->GetBaseType();
        JIT_ASSERT(current != nullptr);
    }
    return current;
}

const CHIR::Type* TypeUtils::StripRef(const CHIR::Type* type) noexcept {
    const auto* current = type;
    if (current->IsRef()) {
        current = static_cast<const CHIR::RefType*>(current)->GetBaseType();
        JIT_ASSERT(current != nullptr);
    }
    return current;
}

const CHIR::ClassType* TypeUtils::AsClassType(const CHIR::Type* type) noexcept {
    const auto* base = StripRef(type);
    return base->IsClass() ? static_cast<const CHIR::ClassType*>(base) : nullptr;
}

const CHIR::ClassType* TypeUtils::ClassOptionPayload(const CHIR::Type* type) {
    if (!type->IsEnum()) {
        return nullptr;
    }
    const auto& option = static_cast<const CHIR::EnumType&>(*type);
    if (!option.IsOption()) {
        return nullptr;
    }
    const auto args = option.GetGenericArgs();
    JIT_ASSERT(args.size() == 1);
    return AsClassType(args.front());
}

size_t TypeUtils::IntegerWidth(const CHIR::Type* type) noexcept {
    using T = CHIR::Type;
    switch (type->GetTypeKind()) {
        case T::TYPE_INT8: case T::TYPE_UINT8: return 8;
        case T::TYPE_INT16: case T::TYPE_UINT16: return 16;
        case T::TYPE_INT32: case T::TYPE_UINT32: return 32;
        case T::TYPE_INT64: case T::TYPE_UINT64:
        case T::TYPE_INT_NATIVE: case T::TYPE_UINT_NATIVE: return 64;
        default: JIT_FAIL("Unknown type for width");
    }
}

size_t TypeUtils::TypeWidth(const CHIR::Type* type) noexcept {
    using T = CHIR::Type;
    if (type->IsBoolean()) {
        return 8;
    }
    if (type->IsRef() || type->IsCPointer() || type->IsCString()) {
        return 64;
    }
    if (type->GetTypeKind() == T::TYPE_FLOAT16) {
        return 16;
    }
    if (type->GetTypeKind() == T::TYPE_RUNE) {
        return 32;
    }
    if (type->GetTypeKind() == T::TYPE_FLOAT32) {
        return 32;
    }
    if (type->GetTypeKind() == T::TYPE_FLOAT64) {
        return 64;
    }
    return IntegerWidth(type);
}

bool TypeUtils::IsFloating(const CHIR::Type* type) noexcept {
    using T = CHIR::Type;
    return type->GetTypeKind() == T::TYPE_FLOAT32 || type->GetTypeKind() == T::TYPE_FLOAT64;
}

bool TypeUtils::IsFloatingRepresentation(const CHIR::Type* type) noexcept {
    using T = CHIR::Type;
    return type->GetTypeKind() == T::TYPE_FLOAT16 || IsFloating(type);
}

void TypeUtils::NormalizeInteger(asmjit::x86::Assembler& assembler, const asmjit::x86::Gp& reg, size_t width, bool isSigned) {
    if (width == 64) {
        return;
    }

    assembler.shl(reg, 64 - width);
    if (isSigned) {
        assembler.sar(reg, 64 - width);
    } else {
        assembler.shr(reg, 64 - width);
    }
}
