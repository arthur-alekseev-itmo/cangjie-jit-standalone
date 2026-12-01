#include "Liveness.h"

#include <utility>

Liveness::Liveness(std::unordered_map<CHIR::Expression*, BitSet> before,
    std::unordered_map<CHIR::Expression*, BitSet> after)
    : livenessBefore(std::move(before)), livenessAfter(std::move(after)) {}

BitSet& Liveness::GetLiveBefore(CHIR::Expression* expression) {
    return livenessBefore.at(expression);
}

BitSet& Liveness::GetLiveAfter(CHIR::Expression* expression) {
    return livenessAfter.at(expression);
}
