#pragma once

#include "Liveness.h"
#include "cangjie/CHIR/CHIR.h"
#include "ValueNumeration.h"

using namespace Cangjie;

class LivenessAnalysis final {
public:
    static Liveness Run(ValueNumeration* numeration, CHIR::Function* function);

private:
    struct Node {
        CHIR::Expression* expression;
        std::vector<size_t> successors;
        BitSet uses;
        BitSet before;
        BitSet after;
    };

    struct State {
        CHIR::BlockGroup& body;
        const ValueNumeration& numeration;
        std::vector<CHIR::Block*> blocks;
        std::vector<Node> nodes;
        std::unordered_map<CHIR::Expression*, size_t> indices;
        std::unordered_map<CHIR::Block*, size_t> entries;
        std::unordered_map<CHIR::BlockGroup*, std::vector<size_t>> groupExits;
        std::unordered_map<CHIR::BlockGroup*, LowValID> exitUses;
        BitSet implicitUses;
    };

    static void CollectNodes(State& state);
    static void AddUse(State& state, Node& node, CHIR::Value* value);
    static void CollectUses(State& state, Node& node);
    static size_t Entry(State& state, CHIR::BlockGroup* group);
    static void ConnectLoop(State& state, Node& node, CHIR::ForIn& loop, size_t continuation);
    static void ConnectExpression(State& state, const std::vector<CHIR::Expression*>& expressions, size_t index);
    static void ConnectNodes(State& state);
    static void ConnectGroupExits(State& state);
    static bool Update(State& state, Node& node);
    static void Solve(State& state);
    static Liveness MakeLiveness(State& state);
};
