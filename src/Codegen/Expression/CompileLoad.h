#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileLoad final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* instruction);
};
