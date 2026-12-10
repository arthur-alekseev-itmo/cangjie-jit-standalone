#pragma once

#include <optional>

#include "Machine/ArgPlacement.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "asmjit/x86.h"

struct FunctionContext;
struct LoweredSignature;

namespace CallEmission {

Location OutgoingLocation(const Location& location);

std::optional<LowValID> PrepareCall(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const std::vector<Cangjie::CHIR::Value*>& args,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement
);

void FinishCall(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const LoweredSignature& signature,
    const ArgPlacement& argPlacement,
    const asmjit::x86::Gp& target,
    std::optional<LowValID> structResult,
    const Cangjie::CHIR::Block* handler
);

}  // namespace CallEmission
