#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileApply final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* apply);
};
