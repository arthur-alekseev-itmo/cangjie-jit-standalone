#include "InterferenceGraph.h"

#include "JitAssert.h"

#include <utility>

InterferenceGraph::InterferenceGraph(ValueNumeration& numeration, std::vector<BitSet> interference)
    : numeration(numeration), interference(std::move(interference)) {}

const BitSet& InterferenceGraph::GetInterference(LowValID valueId) const {
    JIT_ASSERT(valueId < interference.size());
    return interference[valueId];
}

const BitSet& InterferenceGraph::GetInterference(CHIR::Value* value) const {
    return GetInterference(numeration.GetId(value));
}

InterferenceGraph InterferenceGraphBuilder::Run(ValueNumeration& numeration, Liveness& liveness) {
    std::vector<BitSet> interference(numeration.GetValueCount());
    const auto addLiveSet = [&interference](const BitSet& live) {
        const auto values = live.GetValues();
        for (auto value : values) {
            JIT_ASSERT(value < interference.size());
            interference[value].UnionWith(live);
            interference[value].Set(value, false);
        }
    };

    for (const auto& entry : liveness.livenessBefore) {
        addLiveSet(entry.second);
    }

    for (const auto& [expression, live] : liveness.livenessAfter) {
        addLiveSet(live);
        const auto result = expression->GetResult();
        if (!result) {
            continue;
        }

        const auto resultId = numeration.GetId(result);
        for (auto value : live.GetValues()) {
            if (value == resultId) {
                continue;
            }
            interference[resultId].Set(value, true);
            interference[value].Set(resultId, true);
        }
    }
    return InterferenceGraph(numeration, std::move(interference));
}
