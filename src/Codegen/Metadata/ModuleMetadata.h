#pragma once

#include "Codegen/Metadata/FunctionMetadata.h"
#include "Codegen/Metadata/TypeMetadata.h"
#include "Types.h"

#include <vector>

namespace JitMetadata {

struct StaticRoot {
    uintptr_t slotAddress; // Address of writable reference storage, not the reference value.
};

struct NativeFunctionMetadata {
    CodeAddress entry;
    std::vector<uint8_t> descriptor; // Copy to writable storage within rel32 reach of entry - 4.
};

struct NativeModuleMetadata {
    NativeModuleMetadata() = default;
    NativeModuleMetadata(const NativeModuleMetadata&) = delete;
    NativeModuleMetadata& operator=(const NativeModuleMetadata&) = delete;
    NativeModuleMetadata(NativeModuleMetadata&&) noexcept = default;
    NativeModuleMetadata& operator=(NativeModuleMetadata&&) noexcept = default;

    void SetFieldType(size_t typeIndex, size_t fieldIndex, uintptr_t fieldType);

    std::vector<NativeFunctionMetadata> functions;
    std::vector<uintptr_t> rootSlots;
    std::vector<uintptr_t> types;
    std::vector<uintptr_t> templates;
    std::vector<uintptr_t> outerExtensions;
    std::vector<uintptr_t> typeExtensions;
    std::vector<uintptr_t> staticGenericInstances;
    std::vector<uintptr_t> reflectionGenericInstances;
    std::vector<uintptr_t> packages;
    std::vector<CodeAddress> initializers;

private:
    friend struct ModuleMetadata;
    // Must stay writable and must not move or grow after absolute fixups.
    std::vector<uint8_t> data;
};

// Logical publication unit for in-memory code. Not a loader header or an ABI
// record. Keep the referenced code and storage alive while the runtime uses it.
struct ModuleMetadata {
    std::vector<FunctionMetadata> functions;
    std::vector<StaticRoot> staticRoots;
    std::vector<TypeInfo> types;
    std::vector<TypeTemplate> templates;
    std::vector<ExtensionData> extensions;
    std::vector<ExtensionIndex> outerExtensions;
    std::vector<TypeExt> typeExtensions;
    std::vector<LocalTypeIndex> staticGenericInstances;
    std::vector<LocalTypeIndex> reflectionGenericInstances;
    std::vector<PackageInfo> packages;
    std::vector<CodeAddress> initializers; // Invocation order, separate from publication.

    [[nodiscard]] NativeModuleMetadata Serialize(bool stackGrowth) const;
};

} // namespace JitMetadata

