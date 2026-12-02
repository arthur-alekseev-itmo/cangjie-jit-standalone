#include "Types.h"
#include "JitAssert.h"
#include "ValueNumeration.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "cangjie/CHIR/Utils/CHIRCasting.h"

ValueNumeration::ValueNumeration(const LoweredSignature& signature, std::vector<LoweredValue> numberedValues,
    LowValID parameterCount)
    : _signature(&signature),
      _parameterOffset(0),
      _localOffset(parameterCount),
      _endOffset(numberedValues.size()),
      _valueToId(),
      _idToValue(std::move(numberedValues)) {
    _valueToId.reserve(_idToValue.size());
    for (LowValID id = 0; id < _endOffset; ++id) {
        const auto& lowered = _idToValue[id];
        auto value = lowered.kind == LoweredValueKind::LOCAL ? lowered.value :
            (lowered.param->kind == LoweredParamKind::ORIGINAL ? lowered.param->param : nullptr);
        if (value) {
            JIT_CHECKED(_valueToId.emplace(value, id).second);
        }
    }
}

LowValID ValueNumeration::GetId(const CHIR::Value* value) const noexcept {
    return _valueToId.at(value);
}

LowValID ValueNumeration::GetParamId(size_t paramIndex) const noexcept {
    JIT_ASSERT(paramIndex < _localOffset);
    return paramIndex;
}

const LoweredValue& ValueNumeration::GetValue(LowValID id) const noexcept {
    JIT_ASSERT(id < _endOffset);
    return _idToValue[id];
}

const LoweredSignature& ValueNumeration::GetSignature() const noexcept {
    return *_signature;
}

LowValID ValueNumeration::GetParameterOffset() const noexcept {
    return _parameterOffset;
}

LowValID ValueNumeration::GetLocalOffset() const noexcept {
    return _localOffset;
}

LowValID ValueNumeration::GetValueCount() const noexcept {
    return _endOffset - _parameterOffset;
}

ValueNumeration ValueNumerator::Run(const CHIR::Function* function, const LoweredSignature& signature) {
    auto body = function->GetBody();
    JIT_ASSERT(body != nullptr);

    std::vector<LoweredValue> numberedValues;
    numberedValues.reserve(signature.params.size() + function->GetExpressionsNum());
    for (const auto& param : signature.params) {
        numberedValues.push_back(LoweredValue {
            .kind = LoweredValueKind::PARAM,
            .value = nullptr,
            .param = &param,
        });
    }

    auto blocks = body->GetBlocks();
    for (size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex) {
        auto block = blocks[blockIndex];
        if (block->GetFuncOrLambdaBody() != body) {
            continue;
        }
        for (auto expression : block->GetExpressions()) {
            if (auto result = expression->GetResult(); result != nullptr) {
                numberedValues.push_back(LoweredValue {
                    .kind = LoweredValueKind::LOCAL,
                    .value = result,
                    .param = nullptr,
                });
            }
            if (!Cangjie::Is<CHIR::Lambda>(expression)) {
                for (auto group : expression->GetBlockGroups()) {
                    auto nestedBlocks = group->GetBlocks();
                    blocks.insert(blocks.end(), nestedBlocks.begin(), nestedBlocks.end());
                }
            }
        }
    }

    return ValueNumeration(signature, std::move(numberedValues), signature.params.size());
}
