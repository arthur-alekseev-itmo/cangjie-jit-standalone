#include "Liveness.h"

#include <utility>

Liveness::Liveness(std::unordered_map<CHIR::Expression*, BitSet> before,
    std::unordered_map<CHIR::Expression*, BitSet> after)
    : _livenessBefore(std::move(before)), _livenessAfter(std::move(after)) {}

BitSet& Liveness::GetLiveBefore(CHIR::Expression* expression) {
    return _livenessBefore.at(expression);
}

BitSet& Liveness::GetLiveAfter(CHIR::Expression* expression) {
    return _livenessAfter.at(expression);
}
