#pragma once

#include "Machine/Lowering/Lowering.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "Types.h"

using namespace Cangjie;

class ValueNumeration final {
public:
    ValueNumeration(const LoweredSignature& signature, std::vector<LoweredValue> numberedValues, LowValID parameterCount);

    LowValID GetId(const CHIR::Value* value) const noexcept;
    LowValID GetParamId(size_t paramIndex) const noexcept;
    const LoweredValue& GetValue(LowValID id) const noexcept;
    const LoweredSignature& GetSignature() const noexcept;

    LowValID GetParameterOffset() const noexcept;
    LowValID GetLocalOffset() const noexcept;
    LowValID GetValueCount() const noexcept;

private:
    const LoweredSignature* _signature;
    LowValID _parameterOffset;
    LowValID _localOffset;
    LowValID _endOffset;
    std::unordered_map<const CHIR::Value*, LowValID> _valueToId;
    std::vector<LoweredValue> _idToValue;
};

class ValueNumerator final {
public:
    explicit ValueNumerator() = delete;
    static ValueNumeration Run(const LoweredFunctionBody& body, const LoweredSignature& signature);
};

