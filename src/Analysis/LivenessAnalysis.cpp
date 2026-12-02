#include "LivenessAnalysis.h"

#include "JitAssert.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"
#include "cangjie/CHIR/Utils/CHIRCasting.h"

#include <unordered_map>
#include <utility>
#include <vector>

void LivenessAnalysis::CollectNodes(State& state) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    blocks = body.GetBlocks();
    for (size_t blockIndex = 0; blockIndex < blocks.size(); ++blockIndex) {
        auto block = blocks[blockIndex];
        if (block->GetFuncOrLambdaBody() != &body) {
            continue;
        }
        const auto expressions = block->GetExpressions();
        if (!expressions.empty()) {
            entries.emplace(block, nodes.size());
        }
        for (auto expression : expressions) {
            indices.emplace(expression, nodes.size());
            nodes.push_back({.expression = expression, .successors = {}, .uses = {}, .before = {}, .after = {}});
            if (Is<CHIR::Lambda>(expression)) {
                continue;
            }
            for (auto group : expression->GetBlockGroups()) {
                auto nested = group->GetBlocks();
                blocks.insert(blocks.end(), nested.begin(), nested.end());
            }
        }
    }
}

void LivenessAnalysis::AddUse(State& state, Node& node, CHIR::Value* value) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    if ((!value->IsLocalVar() && !value->IsParameter()) || value->GetFuncOrLambdaBody() != &body) {
        return;
    }
    node.uses.Set(numeration.GetId(value), true);
}

void LivenessAnalysis::CollectUses(State& state, Node& node) {
    auto expression = node.expression;
    for (size_t i = 0; i < expression->GetNumOfNonSuccessorOperands(); ++i) {
        AddUse(state, node, expression->GetOperand(i));
    }
    auto lambda = DynamicCast<CHIR::Lambda*>(expression);
    if (!lambda) {
        return;
    }
    for (auto value : lambda->GetCapturedVariables()) {
        AddUse(state, node, value);
    }
}

size_t LivenessAnalysis::Entry(State& state, CHIR::BlockGroup* group) {
    return state.entries.at(group->GetEntryBlock());
}

void LivenessAnalysis::ConnectLoop(State& state, Node& node, CHIR::ForIn& loop, size_t continuation) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    node.successors.push_back(Entry(state, *loop.GetExecutionOrder().begin()));
    const auto bodyEntry = Entry(state, loop.GetBody());
    const auto latchEntry = Entry(state, loop.GetLatch());
    const auto condEntry = Entry(state, loop.GetCond());
    if (Is<CHIR::ForInClosedRange>(&loop)) {
        groupExits[loop.GetBody()].push_back(condEntry);
        groupExits[loop.GetCond()] = {latchEntry, continuation};
        groupExits[loop.GetLatch()].push_back(bodyEntry);
        exitUses.emplace(loop.GetCond(), numeration.GetId(loop.GetLoopCondVar()));
        return;
    }
    if (Is<CHIR::ForInRange>(&loop)) {
        groupExits[loop.GetCond()] = {bodyEntry, continuation};
        groupExits[loop.GetBody()].push_back(latchEntry);
        groupExits[loop.GetLatch()].push_back(condEntry);
        exitUses.emplace(loop.GetCond(), numeration.GetId(loop.GetLoopCondVar()));
        return;
    }
    groupExits[loop.GetLatch()].push_back(condEntry);
    groupExits[loop.GetCond()].push_back(bodyEntry);
    groupExits[loop.GetBody()] = {latchEntry, continuation};
    exitUses.emplace(loop.GetBody(), numeration.GetId(loop.GetLoopCondVar()));
}

void LivenessAnalysis::ConnectExpression(State& state, const std::vector<CHIR::Expression*>& expressions, size_t index) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    auto expression = expressions[index];
    auto& node = nodes[indices.at(expression)];
    CollectUses(state, node);
    if (auto loop = DynamicCast<CHIR::ForIn*>(expression)) {
        JIT_CHECKED(index + 1 < expressions.size());
        ConnectLoop(state, node, *loop, indices.at(expressions[index + 1]));
        return;
    }
    if (auto exclave = DynamicCast<CHIR::Exclave*>(expression)) {
        node.successors.push_back(Entry(state, exclave->GetBody()));
        return;
    }
    if (index + 1 < expressions.size()) {
        node.successors.push_back(indices.at(expressions[index + 1]));
        return;
    }
    for (auto successor : expression->GetSuccessors()) {
        node.successors.push_back(entries.at(successor));
    }
}

void LivenessAnalysis::ConnectNodes(State& state) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    for (auto block : blocks) {
        if (block->GetFuncOrLambdaBody() != &body) {
            continue;
        }
        const auto expressions = block->GetExpressions();
        for (size_t index = 0; index < expressions.size(); ++index) {
            ConnectExpression(state, expressions, index);
        }
    }
}

void LivenessAnalysis::ConnectGroupExits(State& state) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    for (auto block : blocks) {
        if (block->GetFuncOrLambdaBody() != &body) {
            continue;
        }
        auto terminator = block->GetTerminator();
        if (terminator == nullptr || terminator->GetExprKind() != CHIR::ExprKind::EXIT) {
            continue;
        }
        auto& node = nodes[indices.at(terminator)];
        auto group = block->GetParentBlockGroup();
        if (auto it = groupExits.find(group); it != groupExits.end()) {
            node.successors.insert(node.successors.end(), it->second.begin(), it->second.end());
        }
        if (auto it = exitUses.find(group); it != exitUses.end()) {
            node.uses.Set(it->second, true);
        }
    }
}

bool LivenessAnalysis::Update(State& state, Node& node) {
    auto& [body, numeration, blocks, nodes, indices, entries, groupExits, exitUses, implicitUses] = state;
    BitSet after = implicitUses;
    for (auto successor : node.successors) {
        after.UnionWith(nodes[successor].before);
    }
    auto before = after;
    if (auto result = node.expression->GetResult()) {
        before.Set(numeration.GetId(result), false);
    }
    before.UnionWith(node.uses);
    const bool changed = before != node.before || after != node.after;
    node.before = std::move(before);
    node.after = std::move(after);
    return changed;
}

void LivenessAnalysis::Solve(State& state) {
    auto& nodes = state.nodes;
    bool changed;
    do {
        changed = false;
        for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
            changed |= Update(state, *it);
        }
    } while (changed);
}

Liveness LivenessAnalysis::MakeLiveness(State& state) {
    auto& nodes = state.nodes;
    std::unordered_map<CHIR::Expression*, BitSet> before;
    std::unordered_map<CHIR::Expression*, BitSet> after;
    before.reserve(nodes.size());
    after.reserve(nodes.size());
    for (auto& node : nodes) {
        before.emplace(node.expression, std::move(node.before));
        after.emplace(node.expression, std::move(node.after));
    }
    return Liveness(std::move(before), std::move(after));
}

Liveness LivenessAnalysis::Run(ValueNumeration* numeration, CHIR::Function* function) {
    JIT_CHECKED(numeration != nullptr && function != nullptr);
    auto body = function->GetBody();
    JIT_CHECKED(body != nullptr);
    State state{.body = *body, .numeration = *numeration};
    const auto& params = numeration->GetSignature().params;
    for (size_t i = 0; i < params.size(); ++i) {
        if (params[i].kind != LoweredParamKind::ORIGINAL) {
            state.implicitUses.Set(numeration->GetParamId(i), true);
        }
    }
    CollectNodes(state);
    ConnectNodes(state);
    ConnectGroupExits(state);
    Solve(state);
    return MakeLiveness(state);
}
