#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileConstant final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* instruction);
};
