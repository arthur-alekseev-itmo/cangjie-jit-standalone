#pragma once

#include "Machine/Location.h"
#include "Types.h"

#include <vector>

namespace Cangjie::CHIR {
class Expression;
class Function;
class Value;
}

struct LoweredInstruction {
    std::vector<LowValID> defs;
    std::vector<LowValID> uses;
    Cangjie::CHIR::Expression* instruction;
    std::vector<Location> clobbers;
};

using LoweredBlockID = size_t;

struct LoweredBlock {
    std::vector<LoweredInstruction> instructions;
    std::vector<LoweredBlockID> predecessors;
    std::vector<LoweredBlockID> successors;
};

struct LoweredFunctionBody {
    std::vector<LoweredBlock> blocks;
    LoweredBlockID entrypoint;
    std::vector<const Cangjie::CHIR::Value*> values;
};

LoweredFunctionBody LowerBody(const Cangjie::CHIR::Function* function);
bool IsFullCallClobberSet(const std::vector<Location>& clobbers);
