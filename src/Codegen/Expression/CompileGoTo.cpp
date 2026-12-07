#include "CompileGoTo.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"

void CompileGoTo::Compile(FunctionContext* context, const LoweredBlock& block) {
    JIT_ASSERT(block.successors.size() == 1);
    context->codegen.assembler.jmp(context->labels.blocks[block.successors.front()]);
}
