#pragma once

#include "PrettyPrint.h"
#include "Analysis/Liveness.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "Machine/ValuePlacement.h"
#include "Analysis/ValueNumeration.h"

#include <algorithm>

namespace Diagnostics::Visualization::Text {
namespace Detail {
inline std::string InstructionText(const CHIR::Expression& expression) {
    auto text = expression.ToString(0);
    // CHIR appends child bodies; they are rendered in separate blocks.
    if (const auto newline = text.find('\n'); newline != std::string::npos) {
        text.resize(newline);
    }
    return text;
}

template <typename Range, typename PrintElement>
inline void PrintList(std::ostream& out, const Range& values, PrintElement print_element) {
    out << '[';
    for (size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            out << ", ";
        }
        print_element(out, values[i]);
    }
    out << ']';
}
} // namespace Detail

inline void PrintLoweredBody(std::ostream& out, const LoweredFunctionBody& body, const ValueNumeration& values,
    Liveness& liveness, ValuePlacement& placement) {
    const auto print_block = [](std::ostream& stream, LoweredBlockID id) { stream << 'b' << id; };
    const auto print_value = [&](std::ostream& stream, LowValID id) { stream << '%' << values.GetBodyId(id); };
    std::vector<std::string> rows;
    BitSet active;
    size_t width = 0;
    for (const auto& block : body.blocks) {
        for (const auto& instruction : block.instructions) {
            rows.push_back(Detail::InstructionText(*instruction.instruction));
            width = std::max(width, rows.back().size());
            active.UnionWith(liveness.GetLiveBefore(instruction.instruction));
            active.UnionWith(liveness.GetLiveAfter(instruction.instruction));
        }
    }

    for (LowValID id = values.GetLocalOffset(); id < values.GetValueCount(); ++id) {
        if (values.GetValue(id).kind == LoweredValueKind::FRAME_STORAGE) {
            active.Set(id, true);
        }
    }
    const auto columns = active.GetValues();
    out << "  lowered body: entry=b" << body.entrypoint << '\n';
    out << "  CHIR text keeps original IDs; defs, uses, and locations use allocator IDs.\n";
    if (!columns.empty()) {
        out << "  lifetime columns (left to right): ";
        Detail::PrintList(out, columns, [&](std::ostream& stream, LowValID id) {
            stream << '%' << id << '=';
            Print(stream, placement.GetLocation(id));
            if (values.GetValue(id).kind == LoweredValueKind::FRAME_STORAGE) {
                stream << " (whole-function storage)";
            }
        });
        out << "  (+ becomes live or defines storage, | stays live, - stops being live, : reserved storage)\n";
    }
    size_t row = 0;
    for (LoweredBlockID id = 0; id < body.blocks.size(); ++id) {
        const auto& block = body.blocks[id];
        out << "    b" << id << ": preds=";
        Detail::PrintList(out, block.predecessors, print_block);
        out << " succs=";
        Detail::PrintList(out, block.successors, print_block);
        out << '\n';
        for (const auto& instruction : block.instructions) {
            const auto& text = rows[row++];
            out << "      " << text;
            if (!columns.empty()) {
                out << std::string(width - text.size() + 2, ' ') << '[';
                const auto& before = liveness.GetLiveBefore(instruction.instruction);
                const auto& after = liveness.GetLiveAfter(instruction.instruction);
                for (auto value : columns) {
                    if (values.GetValue(value).kind == LoweredValueKind::FRAME_STORAGE) {
                        const bool defined = std::any_of(instruction.defs.begin(), instruction.defs.end(),
                            [&](LowValID def) { return values.GetBodyId(def) == value; });
                        out << (defined ? '+' : ':');
                        continue;
                    }
                    const bool live_before = before.Contains(value);
                    const bool live_after = after.Contains(value);
                    out << (live_before ? (live_after ? '|' : '-') : (live_after ? '+' : ' '));
                }
                out << ']';
            }
            out << "  defs=";
            Detail::PrintList(out, instruction.defs, print_value);
            out << " uses=";
            Detail::PrintList(out, instruction.uses, print_value);
            out << " clobbers=";
            if (IsFullCallClobberSet(instruction.clobbers)) {
                out << "ALL";
            } else {
                Detail::PrintList(out, instruction.clobbers,
                    [](std::ostream& stream, const Location& location) { Print(stream, location); });
            }
            out << '\n';
        }
    }
}
} // namespace Diagnostics::Visualization::Text
