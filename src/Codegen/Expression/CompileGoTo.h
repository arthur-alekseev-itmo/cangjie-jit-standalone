#pragma once

struct FunctionContext;
struct LoweredBlock;

class CompileGoTo final {
public:
    static void Compile(FunctionContext* context, const LoweredBlock& block);
};
