#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileInstanceOf final {
public:
    static void Compile(FunctionContext& context, const LoweredInstruction& instruction);
};
