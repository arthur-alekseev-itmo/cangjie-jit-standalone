#include "CompileBranch.h"

#include "CompileGoTo.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

void CompileBranch::Compile(
    FunctionContext* context,
    const LoweredInstruction& instruction,
    const LoweredBlock& block
) {
    if (block.successors.size() == 1) {
        CompileGoTo::Compile(context, block);
        return;
    }
    const auto& branch = static_cast<const CHIR::Branch&>(*instruction.instruction);
    constexpr auto reg = GPRegisterType::R11;
    constexpr auto width = OperandWidth::BYTE;
    const auto scratch = Location::GpRegister(static_cast<size_t>(reg), reg, width);
    MemoryUtils::Move(context, context->placement.GetLocation(branch.GetCondition()), scratch, width, reg);

    auto& assembler = context->codegen.assembler;
    assembler.test(asmjit::x86::r11b, asmjit::x86::r11b);
    assembler.jnz(context->labels.blocks[block.successors[0]]);
    assembler.jmp(context->labels.blocks[block.successors[1]]);
}
