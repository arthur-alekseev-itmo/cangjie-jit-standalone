#include "TypeRegistry.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "JitAssert.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"
#include "cangjie/CHIR/IR/Type/CustomTypeDef.h"
#include "cangjie/CHIR/IR/Type/Type.h"
#include "Utils/TypeUtils.h"
#include "Utils/AddressUtils.h"

namespace {

bool SupportsClassField(const CHIR::Type* member, CHIR::CHIRBuilder& builder) {
    if (member->IsPrimitive()) {
        return true;
    }
    const auto* type = TypeUtils::AsClassType(member);
    if (!type || member->IsLocalRegion(builder) || type->IsLocalRegion(builder) || type->IsAutoEnv()) {
        return false;
    }
    const auto* definition = type->GetClassDef();
    return !definition->IsGenericDef() && !definition->GetGenericDecl();
}

} // namespace

TypeLayout TypeRegistry::CalculateClassLikeLayout(const CHIR::CustomType& type, const std::vector<CHIR::Type*>& members) {
    TypeLayout result;
    const auto declarations = type.GetCustomTypeDef()->GetAllInstanceVars();
    JIT_ASSERT(members.size() == declarations.size());
    for (size_t i = 0; i < members.size(); ++i) {
        const auto& member = Get(members[i]);
        if (!member.size || !member.alignment) {
            return TypeLayout {.size = std::nullopt, .alignment = std::nullopt};
        }
        result.size = AddressUtils::Align(*result.size, *member.alignment);
        result.fields.push_back(FieldLayout {
            .name = declarations[i].name,
            .type = members[i],
            .offset = *result.size,
        });
        for (auto offset : member.referenceOffsets) {
            result.referenceOffsets.push_back(*result.size + offset);
        }
        *result.size += *member.size;
        result.alignment = std::max(*result.alignment, *member.alignment);
    }
    result.size = AddressUtils::Align(*result.size, *result.alignment);
    return result;
}

TypeLayout TypeRegistry::CalculateTupleLayout(const std::vector<CHIR::Type*>& members) {
    TypeLayout result;
    for (size_t i = 0; i < members.size(); ++i) {
        const auto& member = Get(members[i]);
        if (!member.size || !member.alignment) {
            return TypeLayout {.size = std::nullopt, .alignment = std::nullopt};
        }
        result.size = AddressUtils::Align(*result.size, *member.alignment);
        result.fields.push_back(FieldLayout {
            .name = std::to_string(i),
            .type = members[i],
            .offset = *result.size,
        });
        for (auto offset : member.referenceOffsets) {
            result.referenceOffsets.push_back(*result.size + offset);
        }
        *result.size += *member.size;
        result.alignment = std::max(*result.alignment, *member.alignment);
    }
    result.size = AddressUtils::Align(*result.size, *result.alignment);
    return result;
}

const TypeLayout& TypeRegistry::Get(const CHIR::Type* type)
{
    if (auto found = layouts.find(type); found != layouts.end()) {
        return found->second;
    }

    TypeLayout result = GetImpl(type);
    return layouts.emplace(type, std::move(result)).first->second;
}

const TypeLayout& TypeRegistry::GetClassPayload(const CHIR::ClassType& type) {
    if (const auto found = classPayloads.find(&type); found != classPayloads.end()) {
        return found->second;
    }

    const auto members = const_cast<CHIR::ClassType&>(type).GetInstantiatedMemberTys(builder);
    const bool hasSupportedFields = std::all_of(members.begin(), members.end(), [this](const CHIR::Type* member) {
        return SupportsClassField(member, builder);
    });
    auto layout = hasSupportedFields
        ? CalculateClassLikeLayout(type, members)
        : TypeLayout{.size = std::nullopt, .alignment = std::nullopt};
    return classPayloads.emplace(&type, std::move(layout)).first->second;
}

TypeLayout TypeRegistry::GetImpl(const CHIR::Type* type) {
    if (type->IsGeneric()) {
        return TypeLayout {.size = std::nullopt, .alignment = std::nullopt};
    }
    if (type->IsEnum()) {
        const auto& option = static_cast<const CHIR::EnumType&>(*type);
        JIT_CHECKED(option.IsOption());
        auto members = option.GetGenericArgs();
        JIT_CHECKED(members.size() == 1 && TypeUtils::AsClassType(members.front()));
        members.insert(members.begin(), CHIR::GetFieldOfType(const_cast<CHIR::EnumType&>(option), 0, builder));
        return CalculateTupleLayout(members);
    }
    if (type->IsUnit() || type->IsNothing() || type->IsVoid()) {
        return TypeLayout();
    }

    if (type->IsTuple()) {
        return CalculateTupleLayout(static_cast<const CHIR::TupleType*>(type)->GetElementTypes());
    }

    if (type->IsStruct()) {
        auto& structType = const_cast<CHIR::StructType&>(static_cast<const CHIR::StructType&>(*type));
        return CalculateClassLikeLayout(structType, structType.GetInstantiatedMemberTys(builder));
    }
    
    if (type->IsRef() || type->IsClass() || type->IsRawArray() || type->IsBox()) {
        auto result = TypeLayout {
            .size = sizeof(uint64_t),
            .alignment = sizeof(uint64_t)
        };
        const auto& base = TypeUtils::StripRef(type);
        if (base->IsClass() || base->IsRawArray() || base->IsBox()) {
            result.referenceOffsets.push_back(0);
        }
        return result;
    }

    const auto width = TypeUtils::TypeWidth(type);
    JIT_ASSERT(width != 0);
    return TypeLayout {
        .size = width / 8,
        .alignment = width / 8
    };
}

const TypeLayout& TypeRegistry::GetFieldLayout(const CHIR::Type* type) {
    return type->IsClass() ? GetClassPayload(static_cast<const CHIR::ClassType&>(*type)) : Get(type);
}

FieldLayout TypeRegistry::ResolveField(const CHIR::Type* type, const std::vector<uint64_t>& path)
{
    const CHIR::Type* current = TypeUtils::StripRef(type);
    size_t offset = current->IsClass() ? OBJECT_HEADER_SIZE : 0;
    std::string name;
    for (auto index : path) {
        const auto& layout = GetFieldLayout(current);
        JIT_ASSERT(layout.size.has_value());
        const auto& field = layout.fields[index];
        auto semantic = CHIR::GetFieldOfType(const_cast<CHIR::Type&>(*current), index, builder);
        offset += field.offset;
        current = semantic;
        name = field.name;
    }
    return FieldLayout {
        .name = std::move(name),
        .type = current,
        .offset = offset,
    };
}


FieldLayout TypeRegistry::ResolveField(const CHIR::Type* type, const std::vector<std::string>& path)
{
    const CHIR::Type* current = TypeUtils::StripRef(type);
    std::vector<uint64_t> indices;
    indices.reserve(path.size());
    for (const auto& name : path) {
        const auto& layout = GetFieldLayout(current);
        JIT_ASSERT(layout.size.has_value());
        const auto found = std::find_if(layout.fields.begin(), layout.fields.end(),
            [&](const FieldLayout& field) { return field.name == name; });
        indices.push_back(static_cast<uint64_t>(found - layout.fields.begin()));
        current = found->type;
    }
    return ResolveField(type, indices);
}
