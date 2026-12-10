#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileIntrinsic final {
public:
    static void Compile(FunctionContext& context, const LoweredInstruction& instruction);
};
