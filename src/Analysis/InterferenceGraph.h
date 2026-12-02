#pragma once

#include "Analysis/Liveness.h"
#include "Analysis/ValueNumeration.h"
#include "Utils/BitSet.h"
#include <vector>

class InterferenceGraph {
public:
    InterferenceGraph(ValueNumeration& numeration, std::vector<BitSet> interference);
    const BitSet& GetInterference(LowValID valueId) const;
    const BitSet& GetInterference(CHIR::Value* value) const;

private:
    ValueNumeration& numeration;
    std::vector<BitSet> interference;
};

class InterferenceGraphBuilder {
public:
    static InterferenceGraph Run(ValueNumeration& numeration, Liveness& liveness);
};
