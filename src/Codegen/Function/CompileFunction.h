#pragma once

#include "JitAssert.h"
#include "Types.h"
#include "Context/GlobalContext.h"
#include "Context/FunctionContext.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "JitAssert.h"

using namespace Cangjie;


class EmissionErrorHandler final : public asmjit::ErrorHandler {
    void handleError(asmjit::Error error, const char* message, asmjit::BaseEmitter*) override {
        JIT_FAIL(message);
    }
};

class CompileFunction final {
public:
    /// Compiles a function and returns its absolute address
    CodeAddress Compile(GlobalContext* context, CHIR::Function* function);

private:
    CodeAddress CompileImpl(FunctionContext* context, const LoweredFunctionBody& body);
    CodeAddress Publish(FunctionContext* context);

    /// Save all used callee-saved registers onto the stack
    void EmitSaveRegs(FunctionContext* context);
    /// Restore all used callee-saved registers from the stack
    void EmitRestoreRegs(FunctionContext* context);
    /// Move arguments from Calling Conv locations to their placement
    void EmitArgumentStore(FunctionContext* context);
    /// Emit function prologue
    void EmitPrologue(FunctionContext* context);
    /// Emit function epilogue
    void EmitEpilogue(FunctionContext* context);
    /// Emit the actual function body
    void EmitBody(FunctionContext* context, const LoweredFunctionBody& body);
    /// Load the direct return object's frame slot into the ABI result register.
    void EmitReturnStore(FunctionContext* context);
};
