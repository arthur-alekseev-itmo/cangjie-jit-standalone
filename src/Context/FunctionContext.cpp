#include "FunctionContext.h"

#include "Context/GlobalContext.h"
#include "asmjit/core.h"
#include "asmjit/core/codeholder.h"
#include "asmjit/x86/x86assembler.h"
#include "JitAssert.h"

CodegenContext::CodegenContext(GlobalContext* globalContext) : code(asmjit::CodeHolder()), assembler(asmjit::x86::Assembler()) {
    error = asmjit::kErrorOk;
    code.init(globalContext->asmjitRuntime.environment());
    error = code.attach(&assembler);
}
