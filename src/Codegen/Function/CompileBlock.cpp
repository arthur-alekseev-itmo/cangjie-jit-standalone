#include "CompileBlock.h"

#include "Codegen/Expression/Memory/CompileAllocate.h"
#include "Codegen/Expression/Call/CompileApply.h"
#include "Codegen/Expression/Math/CompileBinop.h"
#include "Codegen/Expression/Control/CompileBranch.h"
#include "Codegen/Expression/Class/CompileClassStaticCast.h"
#include "Codegen/Expression/Memory/CompileConstant.h"
#include "Codegen/Expression/Control/CompileDebug.h"
#include "Codegen/Expression/Exception/CompileException.h"
#include "Codegen/Expression/Control/CompileExit.h"
#include "Codegen/Expression/Memory/CompileField.h"
#include "Codegen/Expression/Control/CompileGoTo.h"
#include "Codegen/Expression/Class/CompileInstanceOf.h"
#include "Codegen/Expression/Call/CompileIntrinsic.h"
#include "Codegen/Expression/Call/CompileInvoke.h"
#include "Codegen/Expression/Memory/CompileLoad.h"
#include "Codegen/Expression/Math/CompileNumericCast.h"
#include "Codegen/Expression/Memory/CompileStore.h"
#include "Codegen/Expression/Memory/CompileTuple.h"
#include "Codegen/Expression/Math/CompileUnary.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileBlock::Compile(FunctionContext* context, LoweredBlockID id, LoweredBlock& block) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.blocks[id]);
    if (block.landingPad) {
        ExceptionEmission::BindLandingPad(*context, *block.landingPad);
    }

    for (auto& instruction : block.instructions) {
        const auto comment = instruction.instruction->ToString(0);
        assembler.setInlineComment(comment.c_str());
        CompileExpression(context, instruction, block);
        assembler.resetInlineComment();
    }
}

void CompileBlock::CompileExpression(
    FunctionContext* context,
    LoweredInstruction& instruction,
    const LoweredBlock& block
) {
    switch (instruction.instruction->GetExprKind()) {
        case CHIR::ExprKind::ALLOCATE:
        case CHIR::ExprKind::TRY_ALLOCATE:
            CompileAllocate::Compile(context, &instruction);
            if (instruction.instruction->GetExprKind() == CHIR::ExprKind::TRY_ALLOCATE) {
                context->codegen.assembler.jmp(context->labels.blocks[block.successors.front()]);
            }
            break;
        case CHIR::ExprKind::APPLY:
        case CHIR::ExprKind::TRY_APPLY:
            CompileApply::Compile(context, &instruction);
            if (instruction.instruction->GetExprKind() == CHIR::ExprKind::TRY_APPLY) {
                context->codegen.assembler.jmp(context->labels.blocks[block.successors.front()]);
            }
            break;
        case CHIR::ExprKind::INVOKE:
        case CHIR::ExprKind::TRY_INVOKE:
            CompileInvoke::Compile(context, instruction);
            if (instruction.instruction->GetExprKind() == CHIR::ExprKind::TRY_INVOKE) {
                context->codegen.assembler.jmp(context->labels.blocks[block.successors.front()]);
            }
            break;
        case CHIR::ExprKind::ADD:
        case CHIR::ExprKind::SUB:
        case CHIR::ExprKind::MUL:
        case CHIR::ExprKind::DIV:
        case CHIR::ExprKind::MOD:
        case CHIR::ExprKind::EXP:
        case CHIR::ExprKind::LSHIFT:
        case CHIR::ExprKind::RSHIFT:
        case CHIR::ExprKind::BITAND:
        case CHIR::ExprKind::BITOR:
        case CHIR::ExprKind::BITXOR:
        case CHIR::ExprKind::LT:
        case CHIR::ExprKind::LE:
        case CHIR::ExprKind::GT:
        case CHIR::ExprKind::GE:
        case CHIR::ExprKind::EQUAL:
        case CHIR::ExprKind::NOTEQUAL:
            CompileBinop::Compile(context, instruction);
            break;
        case CHIR::ExprKind::NEG:
        case CHIR::ExprKind::NOT:
        case CHIR::ExprKind::BITNOT:
            CompileUnary::Compile(context, instruction);
            break;
        case CHIR::ExprKind::CLASS_STATIC_CAST:
            CompileClassStaticCast::Compile(*context, instruction);
            break;
        case CHIR::ExprKind::BRANCH:
            CompileBranch::Compile(context, instruction, block);
            break;
        case CHIR::ExprKind::TUPLE:
            CompileTuple::Compile(context, instruction);
            break;
        case CHIR::ExprKind::CONSTANT:
            CompileConstant::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::DEBUGEXPR:
            CompileDebug::Compile();
            break;
        case CHIR::ExprKind::EXIT:
            CompileExit::Compile(context);
            break;
        case CHIR::ExprKind::FIELD:
        case CHIR::ExprKind::FIELD_BY_NAME:
            CompileField::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::GOTO:
            CompileGoTo::Compile(context, block);
            break;
        case CHIR::ExprKind::GET_EXCEPTION:
        case CHIR::ExprKind::RAISE_EXCEPTION:
            CompileException::Compile(*context, instruction);
            break;
        case CHIR::ExprKind::INSTANCEOF:
            CompileInstanceOf::Compile(*context, instruction);
            break;
        case CHIR::ExprKind::INTRINSIC:
        case CHIR::ExprKind::TRY_INTRINSIC:
            CompileIntrinsic::Compile(*context, instruction);
            if (instruction.instruction->GetExprKind() == CHIR::ExprKind::TRY_INTRINSIC) {
                context->codegen.assembler.jmp(context->labels.blocks[block.successors.front()]);
            }
            break;
        case CHIR::ExprKind::LOAD:
            CompileLoad::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::NUMERIC_CAST:
            CompileNumericCast::Compile(context, &instruction);
            break;
        case CHIR::ExprKind::STORE:
        case CHIR::ExprKind::STORE_ELEMENT_REF:
            CompileStore::Compile(context, &instruction);
            break;
        default:
            std::cerr << instruction.instruction->ToString(0) << std::endl;
            JIT_FAIL("Unsupprted instruction");
            break;
    }
}
