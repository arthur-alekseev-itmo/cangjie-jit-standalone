#pragma once

#include "Machine/Lowering/Lowering.h"

#include <variant>
#include <vector>

namespace Cangjie::CHIR {
class ApplyBase;
class Block;
class FuncCall;
}

struct FrameAddressArgument {
    const CHIR::Value* value;
    size_t size;
};

struct TypeInfoArgument {
    const CHIR::Type* type;
    const CHIR::Function* callee;
};

using LoweredArgument = std::variant<const CHIR::Value*, FrameAddressArgument, TypeInfoArgument>;

enum class CallResultKind { Direct, ValueBuffer, UnitBuffer };

struct CallOperands {
    LoweredSignature signature;
    std::vector<LoweredArgument> arguments;
    CallResultKind result;
};

struct LoweredCall {
    CHIR::Function& callee;
    CallOperands operands;
    const CHIR::Block* handler;
};

namespace CallLowering {
LoweredCall Lower(TypeRegistry& types, const CHIR::ApplyBase& call);
CallOperands LowerOperands(TypeRegistry& types, LoweredSignature signature, const CHIR::FuncCall& call);
} // namespace CallLowering
