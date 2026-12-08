#pragma once

#include "Codegen/Metadata/TypeMetadata.h"
#include "Utils/BinaryUtils.h"

namespace JitMetadata::Detail {

inline constexpr size_t NativeTypeSize = 96;
inline constexpr size_t NativeTemplateSize = 64;
inline constexpr size_t NativeExtensionSize = 40;
inline constexpr uint32_t StaticModifier = 1u << 12;

struct NativeAddress {
    uint64_t value = 0;
    bool local = false;
};

inline NativeAddress LocalAddress(size_t offset) { return {offset, true}; }

template <typename T>
inline T NativeCount(size_t value)
{
    if (value > static_cast<size_t>(std::numeric_limits<T>::max())) {
        throw std::length_error("native metadata count is too large");
    }
    return static_cast<T>(value);
}

// Native records are zero-filled, aligned, and little-endian. References are
// either absolute u64 pointers (local ones fixed up after the image is built)
// or signed i64 displacements from the reference field. Strings are
// NUL-terminated; pointer arrays are packed u64 values, optionally null-ended.
class NativeDataWriter {
public:
    explicit NativeDataWriter(std::vector<uint8_t>& bytes) : out(bytes), bytes_(bytes) {}

    size_t Reserve(size_t size, size_t alignment)
    {
        out.Align(alignment);
        const auto offset = out.Offset();
        if (size > bytes_.max_size() - offset) {
            throw std::length_error("native metadata record is too large");
        }
        bytes_.resize(offset + size, 0);
        return offset;
    }

    size_t String(std::string_view text)
    {
        const auto offset = out.Offset();
        out.WriteCString(text);
        return offset;
    }

    void Pointer(size_t field, NativeAddress address)
    {
        if (address.local) {
            fixups_.emplace_back(field, address.value);
        } else {
            out.PatchLE(field, address.value);
        }
    }

    void Relative(size_t field, size_t target)
    {
        // DataRefOffset64 uses offset from the field, including backward references.
        out.PatchLE(field, uint64_t(target) - field);
    }

    void FinalizePointers()
    {
        const auto base = reinterpret_cast<uintptr_t>(bytes_.data());
        for (const auto& fixup : fixups_) {
            out.PatchLE(fixup.first, uint64_t(base) + fixup.second);
        }
    }

    NativeAddress Resolve(const TypeRef& ref) const
    {
        if (const auto* local = std::get_if<LocalTypeIndex>(&ref)) {
            return LocalAddress(types.at(local->index));
        }
        return CheckedExternal(std::get<RuntimeTypeAddress>(ref).address);
    }

    NativeAddress Resolve(const TemplateRef& ref) const
    {
        if (const auto* local = std::get_if<LocalTemplateIndex>(&ref)) {
            return LocalAddress(templates.at(local->index));
        }
        return CheckedExternal(std::get<RuntimeTemplateAddress>(ref).address);
    }

    NativeAddress Resolve(const TypeTarget& target) const
    {
        return std::visit([this](const auto& ref) { return Resolve(ref); }, target);
    }

    template <typename T, typename GetAddress>
    NativeAddress PointerArray(const std::vector<T>& values, GetAddress getAddress, bool terminated = false)
    {
        if (values.empty()) {
            return {};
        }
        const auto start = Reserve(8 * (values.size() + terminated), 8);
        for (size_t i = 0; i < values.size(); ++i) {
            Pointer(start + 8 * i, getAddress(values[i]));
        }
        return LocalAddress(start);
    }

    static NativeAddress CheckedExternal(uintptr_t address)
    {
        if (address == 0) {
            throw std::invalid_argument("unresolved native metadata address");
        }
        return {address};
    }

    BinaryUtils::Writer out;
    std::vector<size_t> types;
    std::vector<size_t> templates;
    std::vector<size_t> extensions;

private:
    std::vector<uint8_t>& bytes_;
    std::vector<std::pair<size_t, uint64_t>> fixups_;
};

void WriteTypeInfo(NativeDataWriter& data, size_t at, const TypeInfo& record, NativeAddress reflection);
void WriteTypeTemplate(NativeDataWriter& data, size_t at, const TypeTemplate& record, NativeAddress reflection);
void WriteExtension(NativeDataWriter& data, size_t at, const ExtensionData& record);
size_t WriteTypeExt(NativeDataWriter& data, const TypeExt& record);

std::vector<size_t> WriteGenericParameters(NativeDataWriter& data, const std::vector<GenericParameter>& parameters);
NativeAddress WriteTypeReflection(NativeDataWriter& data, uint8_t kind, const std::vector<EnumCase>& cases,
    std::optional<uint32_t> enumDebugFlags, const std::optional<TypeReflection>& reflection, NativeAddress declaringType,
    NativeAddress genericOwner, const std::vector<size_t>& generics, size_t fieldCount);
NativeAddress WriteGenericOwner(NativeDataWriter& data, std::string_view name, size_t owner,
    const std::vector<size_t>& generics);
size_t WritePackage(NativeDataWriter& data, const PackageInfo& package);

} // namespace JitMetadata::Detail
