#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileAllocate final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* apply);
};
