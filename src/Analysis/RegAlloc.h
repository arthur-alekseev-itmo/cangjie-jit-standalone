#pragma once

#include "Analysis/ValueNumeration.h"
#include "Analysis/InterferenceGraph.h"
#include "Context/GlobalContext.h"
#include "Machine/ValueLocations.h"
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
    virtual ValueLocations Run(CHIR::Function* function) = 0;
};

class StackRegAlloc final : public IRegAlloc {
public:
    StackRegAlloc(
        GlobalContext& context,
        ValueNumeration& numeration,
        InterferenceGraph& interference
    ) : context(context), numeration(numeration), interference(interference) {}

    ValueLocations Run(CHIR::Function* function) override;

private:
    GlobalContext& context;
    ValueNumeration& numeration;
    InterferenceGraph& interference;

    std::vector<FrameObject> stackLayout;
    size_t stackTop = 0;
    void TryPlaceValue(const CHIR::Value* value);
};
