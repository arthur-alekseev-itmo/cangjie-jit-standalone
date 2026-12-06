#include "LivenessAnalysis.h"

#include <utility>

namespace {
BitSet GetLiveOut(const LoweredBlock& block, const std::vector<BitSet>& live_in, const BitSet& implicit_uses) {
    auto live = implicit_uses;
    for (auto successor : block.successors) {
        live.UnionWith(live_in[successor]);
    }
    return live;
}

void ApplyTransfer(BitSet& live, const LoweredInstruction& instruction, const std::vector<LowValID>& value_ids) {
    for (auto def : instruction.defs) {
        live.Set(value_ids[def], false);
    }
    for (auto use : instruction.uses) {
        live.Set(value_ids[use], true);
    }
}

std::vector<BitSet> Solve(const LoweredFunctionBody& body, const std::vector<LowValID>& value_ids,
    const BitSet& implicit_uses) {
    std::vector<BitSet> live_in(body.blocks.size());
    bool changed;
    do {
        changed = false;
        for (auto id = body.blocks.size(); id > 0;) {
            const auto& block = body.blocks[--id];
            auto live = GetLiveOut(block, live_in, implicit_uses);
            for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
                ApplyTransfer(live, *it, value_ids);
            }
            if (live != live_in[id]) {
                live_in[id] = std::move(live);
                changed = true;
            }
        }
    } while (changed);
    return live_in;
}
} // namespace

Liveness LivenessAnalysis::Run(const ValueNumeration& numeration, const LoweredFunctionBody& body) {
    // The pipeline IDs include hidden ABI parameters; body-local IDs do not.
    std::vector<LowValID> value_ids;
    value_ids.reserve(body.values.size());
    for (LowValID id = 0; id < body.values.size(); ++id) {
        value_ids.push_back(numeration.GetBodyId(id));
    }
    BitSet implicit_uses;
    const auto& params = numeration.GetSignature().params;
    for (size_t i = 0; i < params.size(); ++i) {
        if (params[i].kind != LoweredParamKind::ORIGINAL) {
            implicit_uses.Set(numeration.GetParamId(i), true);
        }
    }

    const auto live_in = Solve(body, value_ids, implicit_uses);
    size_t instruction_count = 0;
    for (const auto& block : body.blocks) {
        instruction_count += block.instructions.size();
    }
    std::unordered_map<CHIR::Expression*, BitSet> before;
    std::unordered_map<CHIR::Expression*, BitSet> after;
    before.reserve(instruction_count);
    after.reserve(instruction_count);
    for (const auto& block : body.blocks) {
        auto live = GetLiveOut(block, live_in, implicit_uses);
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            after.emplace(it->instruction, live);
            ApplyTransfer(live, *it, value_ids);
            before.emplace(it->instruction, live);
        }
    }
    return Liveness(std::move(before), std::move(after));
}
