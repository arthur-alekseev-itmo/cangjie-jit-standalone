#pragma once

#include <cstdint>

#include <variant>

namespace JitMetadata {

struct RuntimeTypeAddress {
    uintptr_t address;
};

struct RuntimeTemplateAddress {
    uintptr_t address;
};

// Local indices refer to the corresponding vector in ModuleMetadata.
struct LocalTypeIndex {
    uint32_t index;
};

struct LocalTemplateIndex {
    uint32_t index;
};

using TypeRef = std::variant<RuntimeTypeAddress, LocalTypeIndex>;
using TemplateRef = std::variant<RuntimeTemplateAddress, LocalTemplateIndex>;
using TypeTarget = std::variant<TypeRef, TemplateRef>;

struct ExtensionIndex {
    uint32_t index;
};

} // namespace JitMetadata
