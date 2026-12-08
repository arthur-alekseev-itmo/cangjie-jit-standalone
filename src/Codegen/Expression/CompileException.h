#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileException final {
public:
    static void Compile(FunctionContext& context, const LoweredInstruction& instruction);
};
