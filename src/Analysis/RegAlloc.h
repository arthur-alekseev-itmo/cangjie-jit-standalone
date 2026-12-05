#pragma once

#include "Analysis/ValueNumeration.h"
#include "Analysis/InterferenceGraph.h"
#include "Context/GlobalContext.h"
#include "Machine/Lowering/Lowering.h"
#include "Machine/ValuePlacement.h"
#include "cangjie/CHIR/IR/Value/Value.h"

struct FrameObject {
    size_t offset;
    size_t size;
    size_t alignment;
    const CHIR::Type* type;
};


class IRegAlloc {
public:
    virtual ~IRegAlloc() = default;
    virtual ValuePlacement Run(const LoweredFunctionBody& body) = 0;
};

class StackRegAlloc final : public IRegAlloc {
public:
    StackRegAlloc(
        GlobalContext& context,
        ValueNumeration& numeration,
        InterferenceGraph& interference
    ) : context(context), numeration(numeration), interference(interference) {}

    ValuePlacement Run(const LoweredFunctionBody& body) override;

private:
    GlobalContext& context;
    ValueNumeration& numeration;
    InterferenceGraph& interference;

    std::vector<FrameObject> stackLayout;
    size_t stackTop = 0;
    size_t GetLoweredValueSize(const LoweredValue& value, size_t& alignment) const;
    void TryPlaceValue(const LoweredValue& value);
};
