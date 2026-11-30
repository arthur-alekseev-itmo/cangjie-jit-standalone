#pragma once

#include "cangjie/CHIR/CHIR.h"
#include "Types.h"

using namespace Cangjie;

class ValueNumeration final {
public:
    ValueNumeration(std::vector<const CHIR::Value*> numberedValues, Id parameterCount);

    Id GetId(const CHIR::Value* value) const noexcept;
    Id GetId(const CHIR::Parameter* parameter) const noexcept;
    Id GetId(const CHIR::LocalVar* local) const noexcept;

    const CHIR::Value* GetValue(Id id) const noexcept;

    Id GetParameterOffset() const noexcept;
    Id GetLocalOffset() const noexcept;
    Id GetValueCount() const noexcept;

private:
    Id _parameterOffset;
    Id _localOffset;
    Id _endOffset;
    std::unordered_map<const CHIR::Value*, Id> _valueToId;
    std::vector<const CHIR::Value*> _idToValue;
};

class ValueNumerator final {
public:
    explicit ValueNumerator() = delete;
    static ValueNumeration Run(const CHIR::Function* function);
};

