#include "CompileUnary.h"

#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileUnary::Compile(FunctionContext* context, const LoweredInstruction& instruction) {
    using namespace asmjit::x86;
    using Kind = CHIR::UnaryExprKind;
    using Cangjie::OverflowStrategy;
    const auto& expr = static_cast<const CHIR::UnaryExpressionBase&>(*instruction.instruction);
    auto* operand = expr.GetOperand();
    const auto* type = operand->GetType();
    const auto bits = TypeUtils::TypeWidth(type);
    const auto width = SystemVCallingConvention::GetOperandWidth(bits);
    constexpr Gp registers[]{r11b, r11w, r11d, r11};
    const auto& reg = registers[static_cast<size_t>(width)];
    constexpr auto scratch = GPRegisterType::R11;
    const auto value = Location::GpRegister(static_cast<size_t>(scratch), scratch, width);
    const auto& result = context->placement.GetLocation(context->numeration->GetBodyId(instruction.defs.front()));
    auto& a = context->codegen.assembler;
    MemoryUtils::Move(context, context->placement.GetLocation(operand), value, width, scratch);

    switch (expr.GetOpKind()) {
        case Kind::NEG:
            if (TypeUtils::IsFloatingRepresentation(type)) {
                JIT_CHECKED(!(bits == 64 ? a.btc(r11, bits - 1) : a.btc(r11d, bits - 1)));
                break;
            }
            JIT_ASSERT(type->IsInteger());
            if (expr.GetOverflowStrategy() == OverflowStrategy::SATURATING && !type->IsSignedInteger()) {
                JIT_CHECKED(!a.xor_(r11d, r11d));
                break;
            }
            JIT_CHECKED(!a.neg(reg));
            if (expr.GetOverflowStrategy() == OverflowStrategy::SATURATING) {
                const auto done = a.newLabel();
                JIT_CHECKED(!a.jno(done));
                JIT_CHECKED(!a.dec(reg));
                JIT_CHECKED(!a.bind(done));
            }
            break;
        case Kind::NOT:
            JIT_ASSERT(type->IsBoolean());
            JIT_CHECKED(!a.xor_(r11b, 1));
            break;
        case Kind::BITNOT:
            JIT_ASSERT(type->IsInteger());
            JIT_CHECKED(!a.not_(reg));
            break;
    }
    MemoryUtils::Move(context, value, result, width, scratch);
}
