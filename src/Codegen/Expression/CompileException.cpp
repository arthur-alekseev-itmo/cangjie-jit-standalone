#include "CompileException.h"

#include "Codegen/RuntimeCalls.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

namespace {

void CompileGetException(FunctionContext& context, CHIR::Expression& expression) {
    namespace x86 = asmjit::x86;
    constexpr auto width = OperandWidth::QWORD;
    const auto& bindings = *context.global->runtime.GetBindings();
    RuntimeCalls::EmitTrackedCall(context, expression, bindings.GetExceptionWrapper());

    const auto exception = Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, width);
    const auto& result = context.placement.GetLocation(expression.GetResult());
    MemoryUtils::Move(&context, exception, result, width, GPRegisterType::R11);
}

void CompileRaiseException(FunctionContext& context, CHIR::RaiseException& raise) {
    namespace x86 = asmjit::x86;
    constexpr auto width = OperandWidth::QWORD;
    JIT_ASSERT(raise.GetExceptionValue()->GetType()->IsRef());
    const auto& exception = context.placement.GetLocation(raise.GetExceptionValue());
    const auto argument = Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, width);
    MemoryUtils::Move(&context, exception, argument, width, GPRegisterType::R11);

    const auto& bindings = *context.global->runtime.GetBindings();
    RuntimeCalls::EmitTrackedCall(context, raise, bindings.GetThrowException(), raise.GetExceptionBlock());
    context.codegen.assembler.ud2();
}

} // namespace

void CompileException::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    auto& expression = *instruction.instruction;
    switch (expression.GetExprKind()) {
        case CHIR::ExprKind::GET_EXCEPTION:
            CompileGetException(context, expression);
            return;
        case CHIR::ExprKind::RAISE_EXCEPTION:
            CompileRaiseException(context, static_cast<CHIR::RaiseException&>(expression));
            return;
        default:
            JIT_FAIL("unsupported exception instruction");
    }
}
