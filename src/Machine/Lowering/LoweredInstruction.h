#pragma once

#include "Machine/Location.h"
#include "Machine/Lowering/CallLowering.h"
#include "Types.h"

#include <memory>
#include <vector>

namespace Cangjie::CHIR {
class Block;
class Expression;
class Function;
class GetElementRef;
class Type;
class Value;
}

struct LoweredInstruction {
    std::vector<LowValID> defs;
    std::vector<LowValID> uses;
    Cangjie::CHIR::Expression* instruction;
    std::vector<Location> clobbers;
    std::unique_ptr<const LoweredCall> directCall = nullptr;
};

using LoweredBlockID = size_t;

struct LoweredBlock {
    std::vector<LoweredInstruction> instructions;
    std::vector<LoweredBlockID> predecessors;
    std::vector<LoweredBlockID> successors;
    const Cangjie::CHIR::Block* landingPad = nullptr;
};

struct BodyValue {
    const Cangjie::CHIR::Value* value;
    const Cangjie::CHIR::Type* storage_type; // Non-null for synthetic frame storage.
};

struct LoweredFunctionBody {
    std::vector<LoweredBlock> blocks;
    LoweredBlockID entrypoint;
    std::vector<BodyValue> values;
};

LoweredFunctionBody LowerBody(
    const Cangjie::CHIR::Function& function,
    const LoweredSignature& signature,
    TypeRegistry& types
);
bool IsFullCallClobberSet(const std::vector<Location>& clobbers);
const Cangjie::CHIR::GetElementRef* GetRematerializedFieldAddress(const Cangjie::CHIR::Value& value);
