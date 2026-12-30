#pragma once

#include <optional>

#include "Machine/ArgPlacement.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "asmjit/x86.h"

struct FunctionContext;

namespace CallEmission {

struct PreparedCall {
    const LoweredInstruction& instruction;
    ArgPlacement placement;
    size_t stackSize;
    std::optional<LowValID> indirectResult;
};

Location OutgoingLocation(const Location& location);

PreparedCall PrepareCall(FunctionContext* context, const LoweredInstruction& instruction, const CallOperands& operands);

void FinishCall(
    FunctionContext* context,
    const PreparedCall& call,
    const asmjit::x86::Gp& target,
    const Cangjie::CHIR::Block* handler
);

}  // namespace CallEmission
