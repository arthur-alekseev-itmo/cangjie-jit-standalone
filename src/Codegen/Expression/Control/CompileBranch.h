#pragma once

struct FunctionContext;
struct LoweredBlock;
struct LoweredInstruction;

class CompileBranch final {
public:
    static void Compile(FunctionContext* context, const LoweredInstruction& instruction, const LoweredBlock& block);
};
