#pragma once

#include "PrettyPrint.h"
#include "Analysis/Liveness.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "Machine/ValuePlacement.h"
#include "cangjie/CHIR/Utils/CHIRCasting.h"

#include <algorithm>
#include <string_view>

namespace Diagnostics::Visualization::Text {
namespace Detail {
inline void WriteSpaces(std::ostream& out, size_t count) {
    constexpr std::string_view spaces = "                                ";
    while (count > spaces.size()) {
        out << spaces;
        count -= spaces.size();
    }
    out << spaces.substr(0, count);
}

inline const char* LiveColor(LowValID id, bool color) {
    constexpr const char* colors[] = {"\033[36m", "\033[33m", "\033[35m", "\033[32m", "\033[34m", "\033[31m"};
    return color ? colors[id % (sizeof(colors) / sizeof(*colors))] : "";
}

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

// A bar marks a value live immediately before or after an instruction. Columns
// follow lowered value IDs, not CHIR names; hidden parameters have IDs too.
inline void PrintFunction(std::ostream& out, const CHIR::Function& function, Liveness& liveness,
    ValuePlacement& placement, bool color = true) {
    out << "function " << function.GetIdentifier() << '\n';
    const auto* body = function.GetBody();
    if (!body) {
        return;
    }

    struct Row {
        std::string instruction;
        std::vector<LowValID> live;
    };
    std::vector<Row> rows;
    BitSet active;
    size_t instructionWidth = 0;
    auto blocks = body->GetBlocks();
    for (size_t i = 0; i < blocks.size(); ++i) {
        auto* block = blocks[i];
        if (block->GetFuncOrLambdaBody() != body) {
            continue;
        }
        rows.push_back({block->GetIdentifier() + ':', {}});
        for (auto* expression : block->GetExpressions()) {
            auto instruction = "  " + Detail::InstructionText(*expression);
            instructionWidth = std::max(instructionWidth, instruction.size());
            auto live = liveness.GetLiveBefore(expression);
            live.UnionWith(liveness.GetLiveAfter(expression));
            active.UnionWith(live);
            rows.push_back({std::move(instruction), live.GetValues()});
            if (!Cangjie::Is<CHIR::Lambda>(expression)) {
                for (auto* group : expression->GetBlockGroups()) {
                    const auto nested = group->GetBlocks();
                    blocks.insert(blocks.end(), nested.begin(), nested.end());
                }
            }
        }
    }

    const auto columns = active.GetValues();
    const auto* reset = color ? "\033[0m" : "";
    for (const auto& row : rows) {
        out << row.instruction;
        if (row.live.empty()) {
            out << '\n';
            continue;
        }
        Detail::WriteSpaces(out, instructionWidth - row.instruction.size() + 3);
        auto column = columns.begin();
        for (const auto id : row.live) {
            const auto next = std::lower_bound(column, columns.end(), id);
            Detail::WriteSpaces(out, 2 * static_cast<size_t>(next - column));
            out << Detail::LiveColor(id, color) << '#' << reset << ' ';
            column = next + 1;
        }
        Detail::WriteSpaces(out, 2 * static_cast<size_t>(columns.end() - column) + 2);
        bool first = true;
        for (const auto id : row.live) {
            if (!first) {
                out << ", ";
            }
            first = false;
            out << Detail::LiveColor(id, color) << '%' << id << '=';
            Print(out, placement.GetLocation(id));
            out << reset;
        }
        out << '\n';
    }
}

inline void PrintLoweredBody(std::ostream& out, const LoweredFunctionBody& body) {
    const auto print_block = [](std::ostream& stream, LoweredBlockID id) { stream << 'b' << id; };
    const auto print_value = [](std::ostream& stream, LowValID id) { stream << '%' << id; };
    out << "  lowered body (body-local value IDs): entry=b" << body.entrypoint << '\n';
    for (LoweredBlockID id = 0; id < body.blocks.size(); ++id) {
        const auto& block = body.blocks[id];
        out << "    b" << id << ": preds=";
        Detail::PrintList(out, block.predecessors, print_block);
        out << " succs=";
        Detail::PrintList(out, block.successors, print_block);
        out << '\n';
        for (const auto& instruction : block.instructions) {
            out << "      " << Detail::InstructionText(*instruction.instruction) << "  defs=";
            Detail::PrintList(out, instruction.defs, print_value);
            out << " uses=";
            Detail::PrintList(out, instruction.uses, print_value);
            out << " clobbers=";
            Detail::PrintList(out, instruction.clobbers,
                [](std::ostream& stream, const Location& location) { Print(stream, location); });
            out << '\n';
        }
    }
}
} // namespace Diagnostics::Visualization::Text
