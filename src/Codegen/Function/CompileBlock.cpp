#include "CompileBlock.h"
#include "Context/FunctionContext.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include "cangjie/CHIR/IR/Value/Value.h"

void CompileBlock::Compile(FunctionContext* context, CHIR::Block* block) {
    auto& assembler = context->codegen.assembler;
    const auto label = context->labels.GetBlockLabel(assembler, block);
    assembler.bind(label);

    for (auto expr : block->GetExpressions()) {
        CompileExpression(context, expr);
    }
}

void CompileBlock::CompileExpression(FunctionContext* context, CHIR::Expression* block) {
    // TODO
}
