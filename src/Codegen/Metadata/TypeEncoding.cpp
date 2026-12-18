#include "Codegen/Metadata/NativeEncoding.h"

#include <algorithm>

namespace JitMetadata::Detail {

// The TypeInfo GC field is zero for no references, or an inline u64 bitmap
// tagged by bit 63. Bit i marks payload offset 8*i. If a reference needs bit
// 63 or higher, the field points to a 4-byte-aligned u32 byte count followed by
// bitmap bytes with the same bit numbering.
static NativeAddress WriteGcLayout(NativeDataWriter& data, const GcLayout& layout, uint32_t size)
{
    if (layout.referenceOffsets.empty()) {
        return {};
    }
    const auto last = *std::max_element(layout.referenceOffsets.begin(), layout.referenceOffsets.end());
    for (auto offset : layout.referenceOffsets) {
        if (offset % 8 != 0 || uint64_t(offset) + 8 > size) {
            throw std::invalid_argument("GC bitmap reference outside or unaligned in type payload");
        }
    }
    if (last / 8 < 63) {
        uint64_t bitmap = uint64_t{1} << 63; // ShortGCTib tag.
        for (auto offset : layout.referenceOffsets) {
            bitmap |= uint64_t{1} << (offset / 8);
        }
        return {bitmap};
    }
    const auto count = last / 64 + 1;
    std::vector<uint8_t> bitmap(count);
    for (auto offset : layout.referenceOffsets) {
        bitmap[offset / 64] |= 1u << ((offset / 8) % 8);
    }
    data.out.Align(4);
    const auto start = data.out.Offset();
    data.out.WriteLE(count);
    data.out.Append(bitmap);
    return LocalAddress(start);
}

// Inner extensions are a null-terminated array of ExtensionData pointers
// (null if empty). The inherited prefix count is stored in the owning record.
static NativeAddress WriteInnerExtensions(NativeDataWriter& data, const std::vector<ExtensionIndex>& entries,
    uint16_t inheritedCount)
{
    if (inheritedCount > entries.size() || inheritedCount >= 0x4000) {
        throw std::invalid_argument("invalid inherited extension count");
    }
    return data.PointerArray(entries, [&](ExtensionIndex index) {
        return LocalAddress(data.extensions.at(index.index));
    }, true);
}

// TypeInfo (96 bytes, aligned to 16): name pointer at +0; u8 kind/flags at
// +8/+9, u16 field count at +10, u32 payload size at +12, GC word at +16.
// +24 is the runtime UUID; +28/+29/+30 are u8 alignment, i8 type argument
// count, and u16 inherited extension count. The u64 fields at +32 onward are
// field offsets (u32 array), source generic or finalizer, type arguments,
// field types, superclass or component type, inner extensions, runtime method
// table, and reflection, in that order. UUID and method table start at zero.
void WriteTypeInfo(NativeDataWriter& data, size_t at, const TypeInfo& record, NativeAddress reflection)
{
    if ((record.superclass && record.componentType) || (record.sourceGeneric && record.finalizer) ||
        record.alignment == 0 || (record.alignment & (record.alignment - 1)) != 0) {
        throw std::invalid_argument("invalid native TypeInfo operands");
    }
    data.Pointer(at, LocalAddress(data.String(record.name)));
    data.out.PatchLE(at + 8, record.kind);
    data.out.PatchLE(at + 9, record.flags);
    data.out.PatchLE(at + 10, NativeCount<uint16_t>(record.fields.size()));
    data.out.PatchLE(at + 12, record.size);
    data.Pointer(at + 16, WriteGcLayout(data, record.gcLayout, record.size));
    // UUID and mtable start at zero and are assigned by the runtime.
    data.out.PatchLE(at + 28, NativeCount<uint8_t>(record.alignment));
    data.out.PatchLE(at + 29, NativeCount<int8_t>(record.typeArguments.size()));
    data.out.PatchLE(at + 30, record.inheritedExtensionCount);
    if (!record.fields.empty()) {
        const auto offsets = data.Reserve(4 * record.fields.size(), 4);
        for (size_t i = 0; i < record.fields.size(); ++i) {
            data.out.PatchLE(offsets + 4 * i, record.fields[i].offset);
        }
        data.Pointer(at + 32, LocalAddress(offsets));
    }
    data.Pointer(at + 40, record.sourceGeneric ? data.Resolve(*record.sourceGeneric) :
        NativeAddress{record.finalizer.value_or(0)});
    data.Pointer(at + 48, data.PointerArray(record.typeArguments, [&](const TypeRef& type) {
        return data.Resolve(type);
    }));
    data.Pointer(at + TYPE_INFO_FIELD_TYPES_OFFSET, data.PointerArray(record.fields, [&](const FieldLayout& field) {
        return data.Resolve(field.type);
    }));
    const auto& parent = record.componentType ? record.componentType : record.superclass;
    if (parent) {
        data.Pointer(at + 64, data.Resolve(*parent));
    }
    data.Pointer(
        at + TYPE_INFO_INNER_EXTENSIONS_OFFSET,
        WriteInnerExtensions(data, record.innerExtensions, record.inheritedExtensionCount)
    );
    data.Pointer(at + 88, reflection);
}

// TypeTemplate (64 bytes, aligned to 16): name pointer at +0; u8 kind/flags
// at +8/+9, u16 field and parameter counts at +10/+12. The u64 fields from
// +16 are the field resolver array, superclass resolver, finalizer, reflection,
// and inner extensions. The u16 inherited extension count is at +56.
void WriteTypeTemplate(NativeDataWriter& data, size_t at, const TypeTemplate& record, NativeAddress reflection)
{
    data.Pointer(at, LocalAddress(data.String(record.name)));
    data.out.PatchLE(at + 8, record.kind);
    data.out.PatchLE(at + 9, record.flags);
    data.out.PatchLE(at + 10, NativeCount<uint16_t>(record.fieldTypeResolvers.size()));
    data.out.PatchLE(at + 12, NativeCount<uint16_t>(record.parameters.size()));
    data.Pointer(at + 16, data.PointerArray(record.fieldTypeResolvers, NativeDataWriter::CheckedExternal));
    data.out.PatchLE(at + 24, uint64_t(record.superclassResolver.value_or(0)));
    data.out.PatchLE(at + 32, uint64_t(record.finalizer.value_or(0)));
    data.Pointer(at + 40, reflection);
    data.Pointer(at + 48, WriteInnerExtensions(data, record.innerExtensions, record.inheritedExtensionCount));
    data.out.PatchLE(at + 56, record.inheritedExtensionCount);
}

// ExtensionData (40 bytes, aligned to 8): u32 type argument count at +0,
// u8 concrete-interface flag at +4, u8 flags at +5, u16 method count at +6.
// The four u64 fields are target, interface type or resolver, applicability
// callback, and pointer to the table (methods followed by optional outer types).
void WriteExtension(NativeDataWriter& data, size_t at, const ExtensionData& record)
{
    if ((record.typeArgumentCount == 0) != std::holds_alternative<TypeRef>(record.target)) {
        throw std::invalid_argument("native extension target disagrees with argument count");
    }
    const auto* interfaceType = std::get_if<TypeRef>(&record.interfaceType);
    data.out.PatchLE(at, record.typeArgumentCount);
    data.out.PatchLE(at + 4, uint8_t(interfaceType != nullptr));
    if (!record.methodOuterTypes.empty() && record.methodOuterTypes.size() != record.methodSlots.size()) {
        throw std::invalid_argument("native extension outer types disagree with method slots");
    }
    data.out.PatchLE(
        at + 5,
        uint8_t(
            (record.direct ? 0x80 : 0) | (record.dispatchUpToDate ? 0x06 : 0) |
            (!record.methodOuterTypes.empty() ? 0x01 : 0)
        )
    );
    data.out.PatchLE(at + 6, NativeCount<uint16_t>(record.methodSlots.size()));
    data.Pointer(at + 8, data.Resolve(record.target));
    data.Pointer(at + 16, interfaceType ? data.Resolve(*interfaceType) :
        NativeDataWriter::CheckedExternal(std::get<CodeAddress>(record.interfaceType)));
    data.out.PatchLE(at + 24, uint64_t(record.applicabilityCheck.value_or(0)));
    if (!record.methodSlots.empty()) {
        const auto table = data.Reserve((record.methodSlots.size() + record.methodOuterTypes.size()) * 8, 8);
        for (size_t i = 0; i < record.methodSlots.size(); ++i) {
            data.Pointer(table + i * 8, NativeAddress{record.methodSlots[i]});
        }
        for (size_t i = 0; i < record.methodOuterTypes.size(); ++i) {
            data.Pointer(table + (record.methodSlots.size() + i) * 8, data.Resolve(record.methodOuterTypes[i]));
        }
        data.Pointer(at + EXTENSION_FUNCTION_TABLE_OFFSET, LocalAddress(table));
    }
}

// TypeExt (32-byte reservation, aligned to 16): owner pointer at +0, u16
// version at +8, u32 record size at +12 (17, excluding alignment), then a
// u8 can-skip-dispatch-refresh flag at +16.
size_t WriteTypeExt(NativeDataWriter& data, const TypeExt& record)
{
    const auto at = data.Reserve(32, 16); // Header + one byte, rounded up to 16.
    data.Pointer(at, data.Resolve(record.owner));
    data.out.PatchLE(at + 8, record.version);
    data.out.PatchLE<uint32_t>(at + 12, 17);
    data.out.PatchLE(at + 16, uint8_t(record.canSkipDispatchRefresh));
    return at;
}

} // namespace JitMetadata::Detail
