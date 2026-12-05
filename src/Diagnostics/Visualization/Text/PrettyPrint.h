#pragma once

#include "Context/TypeRegistry/TypeLayout.h"
#include "Machine/ArgPlacement.h"
#include "Machine/Lowering/Lowering.h"

#include <ostream>

namespace Diagnostics::Visualization::Text {
namespace Detail {
inline const char* RegisterName(GPRegisterType reg) {
    constexpr const char* names[] = {
        "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rbp", "rsp",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
    };
    static_assert(sizeof(names) / sizeof(*names) == static_cast<unsigned>(GPRegisterType::COUNT));
    const auto index = static_cast<unsigned>(reg);
    return index < static_cast<unsigned>(GPRegisterType::COUNT) ? names[index] : "unknown-gp";
}

inline const char* WidthName(OperandWidth width) {
    switch (width) {
        case OperandWidth::BYTE: return "8";
        case OperandWidth::WORD: return "16";
        case OperandWidth::DWORD: return "32";
        case OperandWidth::QWORD: return "64";
        default: return "?";
    }
}

inline const char* ParameterName(LoweredParamKind kind) {
    switch (kind) {
        case LoweredParamKind::ORIGINAL: return "arg";
        case LoweredParamKind::BASE_POINTER: return "base-pointer";
        case LoweredParamKind::GENERIC_TYPE_INFO: return "generic-type-info";
        case LoweredParamKind::OUTER_TYPE_INFO: return "outer-type-info";
        case LoweredParamKind::THIS_TYPE_INFO: return "this-type-info";
        case LoweredParamKind::INDIRECT_RETURN: return "return-buffer";
    }
    return "unknown-param";
}

inline void PrintOptionalSize(std::ostream& out, std::optional<size_t> size) {
    if (size) {
        out << *size;
    } else {
        out << "unknown";
    }
}
} // namespace Detail

inline void Print(std::ostream& out, const CHIR::Type& type) {
    out << type.ToString();
}

inline void Print(std::ostream& out, const Location& location) {
    if (const auto* gp = location.AsGpRegister()) {
        out << Detail::RegisterName(gp->type) << ':' << Detail::WidthName(gp->width);
    } else if (const auto* simd = location.AsSimdRegister()) {
        out << "xmm" << simd->index << ':' << Detail::WidthName(simd->width);
    } else if (const auto* stack = location.AsStack()) {
        out << (stack->base == Location::StackBase::Frame ? "frame[" : "rsp[") << stack->index << ']';
    } else if (const auto* incoming = location.AsIncomingStack()) {
        out << "incoming[" << incoming->index << ']';
    }
}

inline void Print(std::ostream& out, const LoweredType& type) {
    switch (type.kind) {
        case LoweredParamTypeKind::INTEGER: out << 'i'; break;
        case LoweredParamTypeKind::FLOAT: out << 'f'; break;
        case LoweredParamTypeKind::POINTER: out << "ptr"; break;
    }
    out << type.bitWidth;
}

inline void Print(std::ostream& out, const LoweredParam& param) {
    out << Detail::ParameterName(param.kind) << '[' << param.index << "]: ";
    if (param.type) {
        Print(out, *param.type);
        out << " as ";
    }
    Print(out, param.abiType);
}

inline void Print(std::ostream& out, const LoweredSignature& signature) {
    out << '(';
    for (size_t i = 0; i < signature.params.size(); ++i) {
        if (i != 0) {
            out << ", ";
        }
        Print(out, signature.params[i]);
    }
    out << ") -> ";
    if (signature.returnType) {
        Print(out, *signature.returnType);
        out << " as ";
    }
    if (signature.indirectReturn) {
        out << "indirect";
    } else if (signature.directReturnType) {
        Print(out, *signature.directReturnType);
    } else {
        out << "void";
    }
}

inline void Print(std::ostream& out, const ArgPlacement& placement) {
    out << "args=[";
    for (size_t i = 0; i < placement.parameterLocations.size(); ++i) {
        if (i != 0) {
            out << ", ";
        }
        Print(out, placement.parameterLocations[i]);
    }
    out << "] return=";
    if (placement.returnLocation) {
        Print(out, *placement.returnLocation);
    } else {
        out << "none";
    }
    out << " stack=" << placement.stackSize << "B";
}

inline void Print(std::ostream& out, const TypeLayout& layout) {
    out << "size=";
    Detail::PrintOptionalSize(out, layout.size);
    out << " align=";
    Detail::PrintOptionalSize(out, layout.alignment);
    out << " fields=[";
    for (size_t i = 0; i < layout.fields.size(); ++i) {
        if (i != 0) {
            out << ", ";
        }
        const auto& field = layout.fields[i];
        out << field.name << '@' << field.offset;
        if (field.type) {
            out << ": ";
            Print(out, *field.type);
        }
    }
    out << "] refs=[";
    for (size_t i = 0; i < layout.referenceOffsets.size(); ++i) {
        if (i != 0) {
            out << ", ";
        }
        out << layout.referenceOffsets[i];
    }
    out << ']';
}
} // namespace Diagnostics::Visualization::Text
