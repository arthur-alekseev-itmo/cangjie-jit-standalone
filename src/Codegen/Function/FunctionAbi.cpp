#include "CompileFunction.h"

#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

constexpr auto MOVE_SCRATCH = GPRegisterType::R11;

void CompileFunction::EmitArgumentStore(FunctionContext* context) {
    const auto& params = context->signature.params;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto id = context->numeration->GetParamId(i);
        const auto width = SystemVCallingConvention::GetOperandWidth(params[i].abiType.bitWidth);
        MemoryUtils::Move(
            context,
            context->argumentLocations.parameterLocations[i],
            context->placement.GetLocation(id),
            width,
            MOVE_SCRATCH
        );
    }
}

void CompileFunction::EmitReturnStore(FunctionContext* context) {
    const auto& destination = context->argumentLocations.returnLocation;
    if (!destination) {
        return;
    }
    auto* result = context->function->GetReturnValue();
    const auto width = SystemVCallingConvention::GetOperandWidth(context->signature.directReturnType->bitWidth);
    if (result->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE) {
        namespace x86 = asmjit::x86;
        auto& assembler = context->codegen.assembler;
        MemoryUtils::Move(context, context->placement.GetLocation(result),
            Location::GpRegister(x86::r11.id(), MOVE_SCRATCH, OperandWidth::QWORD), OperandWidth::QWORD, MOVE_SCRATCH);
        if (destination->AsSimdRegister()) {
            if (width == OperandWidth::DWORD) {
                assembler.movss(x86::xmm0, x86::dword_ptr(x86::r11));
            } else {
                assembler.movsd(x86::xmm0, x86::qword_ptr(x86::r11));
            }
        } else {
            const auto bytes = 1u << static_cast<unsigned>(width);
            constexpr x86::Gp result_regs[] = {x86::al, x86::ax, x86::eax, x86::rax};
            assembler.mov(result_regs[static_cast<unsigned>(width)], x86::ptr(x86::r11, 0, bytes));
        }
        return;
    }
    MemoryUtils::Move(context, context->placement.GetLocation(result), *destination, width, MOVE_SCRATCH);
}
