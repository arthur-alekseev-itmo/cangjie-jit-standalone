#pragma once

#include "Machine/Lowering/LoweredInstruction.h"

struct FunctionContext;

class CompileBlock final {
public:
    void Compile(FunctionContext* context, LoweredBlockID id, const LoweredBlock& block);

private:
    void CompileExpression(FunctionContext* context, const LoweredInstruction& instruction);
};
