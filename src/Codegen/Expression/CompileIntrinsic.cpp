#include "CompileIntrinsic.h"

#include "Codegen/RuntimeCalls.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

namespace {

void CompileBeginCatch(FunctionContext& context, CHIR::IntrinsicBase& intrinsic) {
    namespace x86 = asmjit::x86;
    constexpr auto scratch = GPRegisterType::R11;
    constexpr auto width = OperandWidth::QWORD;
    const auto* handler = intrinsic.GetExprKind() == CHIR::ExprKind::TRY_INTRINSIC
        ? static_cast<CHIR::TryIntrinsic&>(intrinsic).GetErrorBlock() : nullptr;
    const auto& exception = context.placement.GetLocation(intrinsic.GetOperand(0));
    const auto argument = Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, width);
    MemoryUtils::Move(&context, exception, argument, width, scratch);

    const auto& bindings = *context.global->runtime.GetBindings();
    RuntimeCalls::EmitTrackedCall(context, intrinsic, bindings.GetPostThrowException(), handler);

    const auto returnedException = Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, width);
    const auto& result = context.placement.GetLocation(intrinsic.GetResult());
    MemoryUtils::Move(&context, returnedException, result, width, scratch);
}

} // namespace

void CompileIntrinsic::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    auto& intrinsic = static_cast<CHIR::IntrinsicBase&>(*instruction.instruction);
    switch (intrinsic.GetIntrinsicKind()) {
        case CHIR::IntrinsicKind::BEGIN_CATCH:
            CompileBeginCatch(context, intrinsic);
            return;
        default:
            JIT_FAIL("unsupported intrinsic instruction");
    }
}
