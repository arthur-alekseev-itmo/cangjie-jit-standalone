#include "CompileApply.h"

#include "CallEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"

namespace {
CodeAddress ResolveTarget(GlobalContext& global, CHIR::Function& callee) {
    if (callee.IsImportedFunc()) {
        return global.runtime.GetPackageLoader().Resolve(callee.GetPackageName(), callee.GetIdentifierWithoutPrefix());
    }
    return global.functions.Request(global, &callee);
}
} // namespace

void CompileApply::Compile(FunctionContext* context, const LoweredInstruction& instruction) {
    JIT_ASSERT(instruction.directCall);
    const auto& call = *instruction.directCall;
    const auto target = ResolveTarget(*context->global, call.callee);
    const auto prepared = CallEmission::PrepareCall(context, instruction, call.operands);
    context->codegen.assembler.mov(asmjit::x86::r11, target);
    CallEmission::FinishCall(context, prepared, asmjit::x86::r11, call.handler);
}
