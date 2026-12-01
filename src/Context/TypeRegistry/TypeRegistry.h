#pragma once

#include "TypeLayout.h"
#include "cangjie/CHIR/IR/CHIRBuilder.h"

class TypeRegistry final {
public:
    explicit TypeRegistry(CHIR::CHIRBuilder& builder) : builder(builder) {}
    const TypeLayout& Get(const CHIR::Type* type);

    FieldLayout ResolveField(const CHIR::Type* type, const std::vector<uint64_t>& path);
    FieldLayout ResolveField(const CHIR::Type* type, const std::vector<std::string>& path);

private:
    TypeLayout CalculateTupleLayout(const CHIR::Type* tupleTy);
    TypeLayout CalculateClassLikeLayout(CHIR::Type* type);
    const TypeLayout& GetFieldLayout(const CHIR::Type* type, TypeLayout& classPayload);
    TypeLayout GetImpl(const CHIR::Type* type);

    CHIR::CHIRBuilder& builder;
    std::unordered_map<const CHIR::Type*, TypeLayout> layouts;
};
