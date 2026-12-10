#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileField final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* instruction);
};
