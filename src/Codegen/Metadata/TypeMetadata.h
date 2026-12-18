#pragma once

#include "Codegen/Metadata/References.h"
#include "Types.h"

#include <optional>
#include <string>
#include <vector>

namespace JitMetadata {

inline constexpr int32_t TYPE_INFO_FIELD_TYPES_OFFSET = 56;
inline constexpr int32_t TYPE_INFO_INNER_EXTENSIONS_OFFSET = 72;
inline constexpr int32_t EXTENSION_FUNCTION_TABLE_OFFSET = 32;

struct GcLayout {
    // Byte offsets from the start of the payload, excluding the object header.
    // For arrays this describes one element.
    std::vector<uint32_t> referenceOffsets;
};

struct FieldLayout {
    TypeRef type;
    uint32_t offset;
};

struct GenericParameter {
    std::string name;
    std::vector<TypeRef> upperBounds;
};

struct GenericParameterIndex {
    uint16_t index;
    bool declaringType; // False selects the method's own parameters.
};

using ReflectedType = std::variant<TypeRef, GenericParameterIndex>;

struct ParameterInfo {
    std::string name;
    ReflectedType type;
    std::optional<CodeAddress> annotation;
};

struct CallableInfo {
    CodeAddress entry;
    ReflectedType result;
    std::vector<ParameterInfo> parameters;
    std::vector<GenericParameter> genericParameters;
    std::optional<CodeAddress> annotation;
};

struct ReflectedField {
    std::string name;
    uint32_t flags;
    TypeRef type;
    std::optional<uint32_t> instanceFieldIndex;
    std::optional<uintptr_t> staticAddress;
    std::optional<CodeAddress> annotation;
};

struct ReflectedFunction {
    std::string name;
    uint32_t flags;
    CallableInfo callable;
};

struct EnumCase {
    std::string name;
    std::optional<CodeAddress> constructorTypeResolver;
    std::optional<CodeAddress> annotation;
};

struct TypeReflection {
    uint32_t flags;
    std::optional<CodeAddress> annotation;
    std::vector<ReflectedField> fields;
    std::vector<ReflectedFunction> methods;
    std::vector<ReflectedFunction> constructors;
};

struct TypeInfo {
    std::string name;
    uint8_t kind; // Runtime type-kind tag.
    uint8_t flags;
    uint32_t size; // Instance size, or element size for an array kind.
    uint32_t alignment;
    GcLayout gcLayout;
    std::vector<FieldLayout> fields;
    std::vector<TypeRef> typeArguments;
    std::optional<TypeRef> superclass;
    std::optional<TypeRef> componentType;
    std::optional<TemplateRef> sourceGeneric;
    std::optional<CodeAddress> finalizer;
    uint16_t inheritedExtensionCount;
    std::optional<uint32_t> enumDebugFlags;
    std::vector<ExtensionIndex> innerExtensions;
    std::vector<EnumCase> enumCases;
    std::optional<TypeReflection> reflection;
};

struct TypeTemplate {
    std::string name;
    uint8_t kind;
    uint8_t flags;
    std::vector<GenericParameter> parameters;
    std::vector<CodeAddress> fieldTypeResolvers;
    std::optional<CodeAddress> superclassResolver;
    std::optional<CodeAddress> finalizer;
    uint16_t inheritedExtensionCount;
    std::optional<uint32_t> enumDebugFlags;
    std::vector<ExtensionIndex> innerExtensions;
    std::vector<EnumCase> enumCases;
    std::optional<TypeReflection> reflection;
};

struct ExtensionData {
    TypeTarget target;
    std::variant<TypeRef, CodeAddress> interfaceType;
    uint32_t typeArgumentCount; // Zero for a concrete target.
    bool direct;
    std::optional<CodeAddress> applicabilityCheck;
    std::vector<CodeAddress> methodSlots;
    std::vector<TypeRef> methodOuterTypes;
    bool dispatchUpToDate = false;
};

struct TypeExt {
    TypeTarget owner;
    uint16_t version;
    bool canSkipDispatchRefresh;
};

struct PackageInfo {
    std::string name;
    std::string module;
    std::string version;
    std::vector<TypeTarget> declaredTypes;
    std::vector<ReflectedField> globals;
    std::vector<ReflectedFunction> functions;
};

} // namespace JitMetadata
