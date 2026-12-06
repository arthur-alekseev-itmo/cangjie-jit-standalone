#include "CompileBlock.h"
#include "Codegen/Expression/CompileAllocate.h"
#include "Codegen/Expression/CompileApply.h"
#include "Codegen/Expression/CompileConstant.h"
#include "Codegen/Expression/CompileField.h"
#include "Codegen/Expression/CompileLoad.h"
#include "Codegen/Expression/CompileStore.h"
#include "Context/FunctionContext.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileBlock::Compile(FunctionContext* context, LoweredBlockID id, LoweredBlock& block) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.blocks[id]);

    for (auto& instruction : block.instructions) {
        const auto comment = instruction.instruction->ToString(0);
        assembler.setInlineComment(comment.c_str());
        CompileExpression(context, instruction);
        assembler.resetInlineComment();
    }
}

void CompileBlock::CompileExpression(FunctionContext* context, LoweredInstruction& instruction) {
    switch (instruction.instruction->GetExprKind()) {
        case CHIR::ExprKind::ALLOCATE:
            CompileAllocate::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::APPLY:
            CompileApply::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::CONSTANT:
            CompileConstant::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::FIELD:
        case CHIR::ExprKind::FIELD_BY_NAME:
            CompileField::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::LOAD:
            CompileLoad::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::STORE:
            CompileStore::Compile(context, &instruction);
            break;
        default:
            break;
    }
}
