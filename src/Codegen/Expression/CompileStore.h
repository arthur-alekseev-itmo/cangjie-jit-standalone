#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileStore final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* instruction);
};
