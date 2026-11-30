#pragma once


#include "Utils/BitSet.h"
#include "cangjie/CHIR/CHIR.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include <unordered_map>

using namespace Cangjie;

class Liveness final {
public:
    Liveness(std::unordered_map<CHIR::Expression*, BitSet> before, std::unordered_map<CHIR::Expression*, BitSet> after);

    BitSet& GetLiveBefore(CHIR::Expression* expression);
    BitSet& GetLiveAfter(CHIR::Expression* expression);

private:
    std::unordered_map<CHIR::Expression*, BitSet> _livenessBefore;
    std::unordered_map<CHIR::Expression*, BitSet> _livenessAfter;
};
