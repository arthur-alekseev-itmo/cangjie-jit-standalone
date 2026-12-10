#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileClassStaticCast final {
public:
    static void Compile(FunctionContext& context, const LoweredInstruction& instruction);
};
