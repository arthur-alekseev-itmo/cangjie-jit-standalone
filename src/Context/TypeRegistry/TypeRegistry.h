#pragma once

#include "TypeLayout.h"
#include "cangjie/CHIR/IR/CHIRBuilder.h"

class TypeRegistry final {
public:
    static constexpr size_t OBJECT_HEADER_SIZE = sizeof(uint64_t);

    explicit TypeRegistry(CHIR::CHIRBuilder& builder) : builder(builder) {}
    CHIR::CHIRBuilder& GetBuilder() const { return builder; }
    const TypeLayout& Get(const CHIR::Type* type);
    const TypeLayout& GetClassPayload(const CHIR::ClassType& type);

    FieldLayout ResolveField(const CHIR::Type* type, const std::vector<uint64_t>& path);
    FieldLayout ResolveField(const CHIR::Type* type, const std::vector<std::string>& path);

private:
    TypeLayout CalculateTupleLayout(const std::vector<CHIR::Type*>& members);
    TypeLayout CalculateClassLikeLayout(const CHIR::CustomType& type, const std::vector<CHIR::Type*>& members);
    const TypeLayout& GetFieldLayout(const CHIR::Type* type);
    TypeLayout GetImpl(const CHIR::Type* type);

    CHIR::CHIRBuilder& builder;
    std::unordered_map<const CHIR::Type*, TypeLayout> layouts;
    std::unordered_map<const CHIR::ClassType*, TypeLayout> classPayloads;
};
