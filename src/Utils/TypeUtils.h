#pragma once

#include "cangjie/CHIR/CHIR.h"
#include <asmjit/x86.h>

using namespace Cangjie;

class TypeUtils {
public:
    static const CHIR::Type* StripRefs(const CHIR::Type* type) noexcept;
    static const CHIR::Type* StripRef(const CHIR::Type* type) noexcept;
    static const CHIR::ClassType* AsClassType(const CHIR::Type* type) noexcept;
    static const CHIR::ClassType* ClassOptionPayload(const CHIR::Type* type);
    static size_t IntegerWidth(const CHIR::Type* type) noexcept;
    static size_t TypeWidth(const CHIR::Type* type) noexcept;
    static bool IsFloating(const CHIR::Type* type) noexcept;
    static bool IsFloatingRepresentation(const CHIR::Type* type) noexcept;
    static void NormalizeInteger(asmjit::x86::Assembler& assembler, const asmjit::x86::Gp& reg, size_t width, bool isSigned);
};
