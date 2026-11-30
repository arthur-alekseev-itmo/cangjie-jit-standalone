#include "Types.h"
#include "JitAssert.h"
#include "ValueNumeration.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "cangjie/CHIR/Utils/CHIRCasting.h"

ValueNumeration::ValueNumeration(std::vector<const CHIR::Value*> numberedValues, Id parameterCount)
    : _parameterOffset(0),
      _localOffset(parameterCount),
      _endOffset(static_cast<Id>(numberedValues.size())),
      _valueToId(),
      _idToValue(std::move(numberedValues)) {
    _valueToId.reserve(_idToValue.size());
    for (size_t index = 0; index < _idToValue.size(); ++index) {
        JIT_CHECKED(_valueToId.emplace(_idToValue[index], static_cast<Id>(index)).second);
    }
}

Id ValueNumeration::GetId(const CHIR::Value* value) const noexcept {
    return _valueToId.at(value);
}

Id ValueNumeration::GetId(const CHIR::Parameter* parameter) const noexcept {
    return GetId(static_cast<const CHIR::Value*>(parameter));
}

Id ValueNumeration::GetId(const CHIR::LocalVar* local) const noexcept {
    return GetId(static_cast<const CHIR::Value*>(local));
}

const CHIR::Value* ValueNumeration::GetValue(Id id) const noexcept {
    JIT_ASSERT(id < _endOffset);
    return _idToValue[id];
}

Id ValueNumeration::GetParameterOffset() const noexcept {
    return _parameterOffset;
}

Id ValueNumeration::GetLocalOffset() const noexcept {
    return _localOffset;
}

Id ValueNumeration::GetValueCount() const noexcept {
    return _endOffset - _parameterOffset;
}

ValueNumeration ValueNumerator::Run(const CHIR::Function* function) {
    auto body = function->GetBody();
    JIT_ASSERT(body != nullptr);

    const auto& parameters = function->GetParams();

    std::vector<const CHIR::Value*> numberedValues;
    numberedValues.reserve(parameters.size() + function->GetExpressionsNum());
    numberedValues.insert(numberedValues.end(), parameters.begin(), parameters.end());

    auto blocks = body->GetBlocks();
    for (size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex) {
        auto block = blocks[blockIndex];
        if (block->GetFuncOrLambdaBody() != body) {
            continue;
        }
        for (auto expression : block->GetExpressions()) {
            if (auto result = expression->GetResult(); result != nullptr) {
                numberedValues.push_back(result);
            }
            if (!Cangjie::Is<CHIR::Lambda>(expression)) {
                for (auto group : expression->GetBlockGroups()) {
                    auto nestedBlocks = group->GetBlocks();
                    blocks.insert(blocks.end(), nestedBlocks.begin(), nestedBlocks.end());
                }
            }
        }
    }

    return ValueNumeration(std::move(numberedValues), static_cast<Id>(parameters.size()));
}
