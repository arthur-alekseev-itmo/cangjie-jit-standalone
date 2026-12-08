#include "Codegen/Metadata/NativeEncoding.h"

namespace JitMetadata::Detail {

inline constexpr uint8_t GenericParameterKind = 255; // TYPE_KIND_GENERIC_TI (-1).
inline constexpr uint8_t GenericCustomKind = 254; // TYPE_KIND_GENERIC_CUSTOM (-2).

// Generic parameter (32 bytes, aligned to 8): name pointer at +0, kind tag
// 255 at +8, u32 upper-bound count at +12, and pointer to the bound array at +16.
std::vector<size_t> WriteGenericParameters(NativeDataWriter& data,
    const std::vector<GenericParameter>& parameters)
{
    std::vector<size_t> records;
    records.reserve(parameters.size());
    for (const auto& parameter : parameters) {
        const auto at = data.Reserve(32, 8);
        data.Pointer(at, LocalAddress(data.String(parameter.name)));
        data.out.PatchLE(at + 8, GenericParameterKind);
        data.out.PatchLE(at + 12, NativeCount<uint32_t>(parameter.upperBounds.size()));
        data.Pointer(at + 16, data.PointerArray(parameter.upperBounds, [&](const TypeRef& type) {
            return data.Resolve(type);
        }));
        records.push_back(at);
    }
    return records;
}

inline NativeAddress ResolveReflectedType(const NativeDataWriter& data, const ReflectedType& type,
    const std::vector<size_t>& methodGenerics, const std::vector<size_t>& declaringGenerics)
{
    if (const auto* concrete = std::get_if<TypeRef>(&type)) {
        return data.Resolve(*concrete);
    }
    const auto index = std::get<GenericParameterIndex>(type);
    return LocalAddress((index.declaringType ? declaringGenerics : methodGenerics).at(index.index));
}

// MethodInfo (64 bytes, aligned to 8): name rel64 at +0; u32 flags and two u16
// counts (parameters, generics) at +8; u64 entry, result type, annotation, and
// declaring type at +16 through +40; parameter and generic array rel64s at
// +48/+56. Each 32-byte parameter is [name rel64, u32 index, u32 generic flag,
// type pointer, annotation pointer]. The generic array holds u64 pointers.
inline size_t WriteMethod(NativeDataWriter& data, const ReflectedFunction& method, NativeAddress declaringType,
    const std::vector<size_t>& declaringGenerics)
{
    const auto& callable = method.callable;
    const auto at = data.Reserve(64, 8); // MethodInfo.
    data.Relative(at, data.String(method.name));
    data.out.PatchLE(at + 8, method.flags);
    data.out.PatchLE(at + 12, NativeCount<uint16_t>(callable.parameters.size()));
    data.out.PatchLE(at + 14, NativeCount<uint16_t>(callable.genericParameters.size()));
    data.out.PatchLE(at + 16, uint64_t(callable.entry));
    data.out.PatchLE(at + 32, uint64_t(callable.annotation.value_or(0)));
    data.Pointer(at + 40, declaringType);
    const auto generics = WriteGenericParameters(data, callable.genericParameters);
    data.Pointer(at + 24, ResolveReflectedType(data, callable.result, generics, declaringGenerics));
    if (!callable.parameters.empty()) {
        constexpr size_t parameterSize = 32;
        const auto start = data.Reserve(parameterSize * callable.parameters.size(), 8);
        data.Relative(at + 48, start);
        for (size_t i = 0; i < callable.parameters.size(); ++i) {
            const auto paramAt = start + i * parameterSize;
            const auto& parameter = callable.parameters[i];
            data.Relative(paramAt, data.String(parameter.name));
            data.out.PatchLE(paramAt + 8, static_cast<uint32_t>(i));
            data.out.PatchLE(paramAt + 12, uint32_t(std::holds_alternative<GenericParameterIndex>(parameter.type)));
            data.Pointer(paramAt + 16, ResolveReflectedType(data, parameter.type, generics, declaringGenerics));
            data.out.PatchLE(paramAt + 24, uint64_t(parameter.annotation.value_or(0)));
        }
    }
    if (!generics.empty()) {
        const auto start = data.Reserve(8 * generics.size(), 8);
        data.Relative(at + 56, start);
        for (size_t i = 0; i < generics.size(); ++i) {
            data.Pointer(start + 8 * i, LocalAddress(generics[i]));
        }
    }
    return at;
}

// StaticFieldInfo (40 bytes, aligned to 8): name rel64, u32 flags, 4 bytes of
// padding, then u64 type, storage address, and annotation.
inline size_t WriteStaticField(NativeDataWriter& data, const ReflectedField& field)
{
    if (field.instanceFieldIndex || !field.staticAddress || *field.staticAddress == 0) {
        throw std::invalid_argument("reflected static field needs a storage address");
    }
    const auto at = data.Reserve(40, 8);
    data.Relative(at, data.String(field.name));
    data.out.PatchLE(at + 8, field.flags);
    data.Pointer(at + 16, data.Resolve(field.type));
    data.out.PatchLE(at + 24, uint64_t(*field.staticAddress));
    data.out.PatchLE(at + 32, uint64_t(field.annotation.value_or(0)));
    return at;
}

struct MethodGroups {
    std::vector<const ReflectedFunction*> instance;
    std::vector<const ReflectedFunction*> statics;

    explicit MethodGroups(const TypeReflection& reflection)
    {
        for (const auto& constructor : reflection.constructors) {
            ((constructor.flags & StaticModifier) ? statics : instance).push_back(&constructor);
        }
        for (const auto& method : reflection.methods) {
            ((method.flags & StaticModifier) ? statics : instance).push_back(&method);
        }
    }

    size_t Write(NativeDataWriter& data, size_t table, NativeAddress declaringType,
        const std::vector<size_t>& declaringGenerics) const
    {
        for (const auto* group : {&instance, &statics}) {
            for (const auto* method : *group) {
                data.Relative(table, WriteMethod(data, *method, declaringType, declaringGenerics));
                table += 8;
            }
        }
        return table;
    }
};

// Ordinary type reflection begins with a field-name array rel64, then u32
// flags, two u16 field counts (instance/static), two u32 method counts
// (instance/static), and u64 annotation and generic-owner pointers. The
// 40-byte header is followed by rel64s for instance fields, static fields,
// instance methods, then static methods. The name array has one rel64 per
// physical field. Each 16-byte instance field is [u32 flags, u32 physical
// field index, u64 annotation].
inline void WriteOrdinaryReflection(NativeDataWriter& data, size_t at, const TypeReflection& reflection,
    NativeAddress declaringType, NativeAddress genericOwner, const std::vector<size_t>& generics, size_t fieldCount)
{
    MethodGroups methods(reflection);
    size_t instanceCount = 0;
    for (const auto& field : reflection.fields) {
        instanceCount += field.instanceFieldIndex.has_value();
    }
    data.out.PatchLE(at + 8, reflection.flags);
    data.out.PatchLE(at + 12, NativeCount<uint16_t>(instanceCount));
    data.out.PatchLE(at + 14, NativeCount<uint16_t>(reflection.fields.size() - instanceCount));
    data.out.PatchLE(at + 16, NativeCount<uint32_t>(methods.instance.size()));
    data.out.PatchLE(at + 20, NativeCount<uint32_t>(methods.statics.size()));
    data.out.PatchLE(at + 24, uint64_t(reflection.annotation.value_or(0)));
    data.Pointer(at + 32, genericOwner);

    // Field names are indexed by physical field index, not reflection order.
    if (fieldCount != 0) {
        const auto names = data.Reserve(8 * fieldCount, 8);
        data.Relative(at, names);
        const auto emptyName = data.String("");
        for (size_t i = 0; i < fieldCount; ++i) {
            data.Relative(names + 8 * i, emptyName);
        }
        size_t instanceRef = at + 40;
        size_t staticRef = instanceRef + 8 * instanceCount;
        for (const auto& field : reflection.fields) {
            if (!field.instanceFieldIndex) {
                data.Relative(staticRef, WriteStaticField(data, field));
                staticRef += 8;
                continue;
            }
            const auto index = *field.instanceFieldIndex;
            if (index >= fieldCount || field.staticAddress) {
                throw std::invalid_argument("invalid reflected instance field index");
            }
            data.Relative(names + 8 * index, data.String(field.name));
            const auto entry = data.Reserve(16, 8); // InstanceFieldInfo.
            data.out.PatchLE(entry, field.flags);
            data.out.PatchLE(entry + 4, index);
            data.out.PatchLE(entry + 8, uint64_t(field.annotation.value_or(0)));
            data.Relative(instanceRef, entry);
            instanceRef += 8;
        }
    } else {
        auto fieldRef = at + 40;
        for (const auto& field : reflection.fields) {
            data.Relative(fieldRef, WriteStaticField(data, field));
            fieldRef += 8;
        }
    }
    methods.Write(data, at + 40 + 8 * reflection.fields.size(), declaringType, generics);
}

inline bool IsEnumKind(uint8_t kind) { return kind == 23 || kind == 132; } // Enum or temporary enum.

// EnumInfo uses a 16-byte prefix: case-array rel64, u32 flags, u32 case count.
// Each 16-byte case is [name rel64, u64 constructor type resolver]. With
// reflection, the header grows to 40 bytes: two u32 method counts
// (instance/static), then u64 annotation and generic-owner pointers. The
// tail holds instance and static method rel64s followed by u64 case annotations.
// Non-enum types use the ordinary reflection layout.
NativeAddress WriteTypeReflection(NativeDataWriter& data, uint8_t kind, const std::vector<EnumCase>& cases,
    std::optional<uint32_t> enumDebugFlags, const std::optional<TypeReflection>& reflection, NativeAddress declaringType,
    NativeAddress genericOwner, const std::vector<size_t>& generics, size_t fieldCount)
{
    if (!IsEnumKind(kind)) {
        if (enumDebugFlags || !cases.empty()) {
            throw std::invalid_argument("enum metadata on a non-enum type");
        }
        if (!reflection) {
            return {};
        }
        const auto refs = reflection->fields.size() + reflection->methods.size() + reflection->constructors.size();
        const auto at = data.Reserve(40 + 8 * refs, 8);
        WriteOrdinaryReflection(data, at, *reflection, declaringType, genericOwner, generics, fieldCount);
        return LocalAddress(at);
    }
    if (!reflection && !enumDebugFlags && cases.empty()) {
        return {};
    }
    if (reflection && !reflection->fields.empty()) {
        throw std::invalid_argument("native EnumInfo has no field-reflection table");
    }
    const auto methodCount = reflection ? reflection->methods.size() + reflection->constructors.size() : 0;
    const auto at = data.Reserve(reflection ? 40 + 8 * (methodCount + cases.size()) : 16, 8);
    data.out.PatchLE(at + 8, reflection ? reflection->flags : enumDebugFlags.value_or(0));
    data.out.PatchLE(at + 12, NativeCount<uint32_t>(cases.size()));
    // The runtime can replace resolver pointers with TypeInfo when parsing the enum.
    if (!cases.empty()) {
        const auto start = data.Reserve(16 * cases.size(), 8);
        data.Relative(at, start);
        for (size_t i = 0; i < cases.size(); ++i) {
            const auto ctor = start + 16 * i;
            data.Relative(ctor, data.String(cases[i].name));
            data.out.PatchLE(ctor + 8, uint64_t(cases[i].constructorTypeResolver.value_or(0)));
        }
    }
    if (reflection) {
        MethodGroups methods(*reflection);
        data.out.PatchLE(at + 16, NativeCount<uint32_t>(methods.instance.size()));
        data.out.PatchLE(at + 20, NativeCount<uint32_t>(methods.statics.size()));
        data.out.PatchLE(at + 24, uint64_t(reflection->annotation.value_or(0)));
        data.Pointer(at + 32, genericOwner);
        auto annotation = methods.Write(data, at + 40, declaringType, generics);
        for (const auto& ctor : cases) {
            data.out.PatchLE(annotation, uint64_t(ctor.annotation.value_or(0)));
            annotation += 8;
        }
    }
    return LocalAddress(at);
}

// Generic owner (32 bytes, aligned to 8): name pointer at +0, kind tag 254
// and u8 parameter count at +8/+9, then pointers to the generic parameter
// array and owning record at +16/+24.
NativeAddress WriteGenericOwner(NativeDataWriter& data, std::string_view name, size_t owner,
    const std::vector<size_t>& generics)
{
    const auto at = data.Reserve(32, 8);
    data.Pointer(at, LocalAddress(data.String(name)));
    data.out.PatchLE(at + 8, GenericCustomKind);
    data.out.PatchLE(at + 9, NativeCount<uint8_t>(generics.size()));
    data.Pointer(at + 16, data.PointerArray(generics, LocalAddress));
    data.Pointer(at + 24, LocalAddress(owner));
    return LocalAddress(at);
}

// PackageInfo (72-byte header, aligned to 16): u32 counts at +8, +12, +16,
// +20 for types, templates, functions, and globals; u8 validity at +24;
// module, package name, and version rel64s at +32/+40/+48. The tail has one
// 8-byte entry per member, in that count order: absolute type/template
// pointers, then rel64s to MethodInfo and StaticFieldInfo records.
size_t WritePackage(NativeDataWriter& data, const PackageInfo& package)
{
    constexpr size_t headerSize = 72;
    const auto count = package.declaredTypes.size() + package.functions.size() + package.globals.size();
    const auto at = data.Reserve(headerSize + 8 * count, 16);
    auto entry = at + headerSize;
    uint32_t types = 0;
    uint32_t templates = 0;
    for (const auto& target : package.declaredTypes) {
        if (const auto* type = std::get_if<TypeRef>(&target)) {
            data.Pointer(entry, data.Resolve(*type));
            entry += 8;
            ++types;
        }
    }
    for (const auto& target : package.declaredTypes) {
        if (const auto* record = std::get_if<TemplateRef>(&target)) {
            data.Pointer(entry, data.Resolve(*record));
            entry += 8;
            ++templates;
        }
    }
    data.out.PatchLE(at + 8, types);
    data.out.PatchLE(at + 12, templates);
    data.out.PatchLE(at + 16, NativeCount<uint32_t>(package.functions.size()));
    data.out.PatchLE(at + 20, NativeCount<uint32_t>(package.globals.size()));
    data.out.PatchLE<uint8_t>(at + 24, 1); // isValid.
    data.Relative(at + 32, data.String(package.module));
    data.Relative(at + 40, data.String(package.name));
    data.Relative(at + 48, data.String(package.version));
    for (const auto& method : package.functions) {
        data.Relative(entry, WriteMethod(data, method, {}, {}));
        entry += 8;
    }
    for (const auto& field : package.globals) {
        data.Relative(entry, WriteStaticField(data, field));
        entry += 8;
    }
    return at;
}

} // namespace JitMetadata::Detail
