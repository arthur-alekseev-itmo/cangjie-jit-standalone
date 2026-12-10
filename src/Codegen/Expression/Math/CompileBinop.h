#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileBinop final {
public:
    static void Compile(FunctionContext* context, const LoweredInstruction& instruction);
};
