#include "CompileBlock.h"
#include "Context/FunctionContext.h"

void CompileBlock::Compile(FunctionContext* context, LoweredBlockID id, const LoweredBlock& block) {
    context->codegen.assembler.bind(context->labels.blocks[id]);

    for (const auto& instruction : block.instructions) {
        CompileExpression(context, instruction);
    }
}

void CompileBlock::CompileExpression(FunctionContext*, const LoweredInstruction&) {
    // TODO
}
