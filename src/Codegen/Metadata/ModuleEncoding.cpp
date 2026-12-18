#include "Codegen/Metadata/ModuleMetadata.h"
#include "Codegen/Metadata/NativeEncoding.h"

#include <cstring>

namespace JitMetadata {

void NativeModuleMetadata::SetFieldType(size_t typeIndex, size_t fieldIndex, uintptr_t fieldType)
{
    uintptr_t fieldTypes;
    const auto address = types.at(typeIndex) + TYPE_INFO_FIELD_TYPES_OFFSET;
    std::memcpy(&fieldTypes, reinterpret_cast<const void*>(address), sizeof(fieldTypes));
    const auto slot = fieldTypes + fieldIndex * sizeof(fieldType);
    std::memcpy(reinterpret_cast<void*>(slot), &fieldType, sizeof(fieldType));
}

// Native module metadata is not a single wire record. Its data buffer begins
// with aligned arrays of TypeInfo, TypeTemplate, and ExtensionData records,
// followed by their payloads, TypeExt records, and PackageInfo records and
// payloads. Local absolute pointers are fixed up against the final buffer base.
// Registration lists (record addresses, generic instances, static root slots,
// initializers) and per-function descriptor blobs are returned out of band.
NativeModuleMetadata ModuleMetadata::Serialize(bool stackGrowth) const
{
    using namespace Detail;
    NativeModuleMetadata native;
    NativeDataWriter data(native.data);
    data.types.reserve(types.size());
    data.templates.reserve(templates.size());
    data.extensions.reserve(extensions.size());
    for (size_t i = 0; i < types.size(); ++i) {
        data.types.push_back(data.Reserve(NativeTypeSize, 16));
    }
    for (size_t i = 0; i < templates.size(); ++i) {
        data.templates.push_back(data.Reserve(NativeTemplateSize, 16));
    }
    for (size_t i = 0; i < extensions.size(); ++i) {
        data.extensions.push_back(data.Reserve(NativeExtensionSize, 8));
    }
    for (size_t i = 0; i < extensions.size(); ++i) {
        WriteExtension(data, data.extensions[i], extensions[i]);
    }
    // Template reflection owns the type-level generic parameter identities.
    for (size_t i = 0; i < templates.size(); ++i) {
        const auto& record = templates[i];
        const auto at = data.templates[i];
        std::vector<size_t> generics;
        NativeAddress genericOwner;
        if (record.reflection && !record.parameters.empty()) {
            generics = WriteGenericParameters(data, record.parameters);
            genericOwner = WriteGenericOwner(data, record.name, at, generics);
        }
        const auto reflection = WriteTypeReflection(data, record.kind, record.enumCases, record.enumDebugFlags,
            record.reflection, {}, genericOwner, generics, record.fieldTypeResolvers.size());
        WriteTypeTemplate(data, at, record, reflection);
    }
    for (size_t i = 0; i < types.size(); ++i) {
        const auto& record = types[i];
        const auto at = data.types[i];
        const auto reflection = WriteTypeReflection(data, record.kind, record.enumCases, record.enumDebugFlags,
            record.reflection, LocalAddress(at), {}, {}, record.fields.size());
        WriteTypeInfo(data, at, record, reflection);
    }
    std::vector<size_t> typeExtOffsets;
    typeExtOffsets.reserve(typeExtensions.size());
    for (const auto& record : typeExtensions) {
        typeExtOffsets.push_back(WriteTypeExt(data, record));
    }
    std::vector<size_t> packageOffsets;
    packageOffsets.reserve(packages.size());
    for (const auto& package : packages) {
        packageOffsets.push_back(WritePackage(data, package));
    }

    data.FinalizePointers();
    const auto base = reinterpret_cast<uintptr_t>(native.data.data());
    const auto publishOffsets = [base](const std::vector<size_t>& offsets, std::vector<uintptr_t>& addresses) {
        addresses.reserve(offsets.size());
        for (auto offset : offsets) {
            addresses.push_back(base + offset);
        }
    };
    publishOffsets(data.types, native.types);
    publishOffsets(data.templates, native.templates);
    publishOffsets(typeExtOffsets, native.typeExtensions);
    publishOffsets(packageOffsets, native.packages);
    native.outerExtensions.reserve(outerExtensions.size());
    for (auto index : outerExtensions) {
        native.outerExtensions.push_back(base + data.extensions.at(index.index));
    }
    const auto publishInstances = [&](const std::vector<LocalTypeIndex>& indices, std::vector<uintptr_t>& addresses) {
        addresses.reserve(indices.size());
        for (auto index : indices) {
            addresses.push_back(native.types.at(index.index));
        }
    };
    publishInstances(staticGenericInstances, native.staticGenericInstances);
    publishInstances(reflectionGenericInstances, native.reflectionGenericInstances);
    native.rootSlots.reserve(staticRoots.size());
    for (const auto& root : staticRoots) {
        if (root.slotAddress == 0 || root.slotAddress % 8 != 0) {
            throw std::invalid_argument("invalid native static root slot");
        }
        native.rootSlots.push_back(root.slotAddress);
    }
    native.initializers = initializers;
    native.functions.reserve(functions.size());
    for (const auto& function : functions) {
        native.functions.push_back({function.entry, function.Serialize(stackGrowth, native.types)});
    }
    return native;
}

} // namespace JitMetadata
