#pragma once

struct FunctionContext;
struct LoweredInstruction;

class CompileNumericCast final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction* instruction);
};
