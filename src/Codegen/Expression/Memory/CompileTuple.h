#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileTuple final {
public:
    static void Compile(FunctionContext* context, const LoweredInstruction& instruction);
};
