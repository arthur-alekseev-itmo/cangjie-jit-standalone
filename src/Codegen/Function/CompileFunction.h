#pragma once

#include "cangjie/CHIR/CHIR.h"
#include "Types.h"
#include "Context/GlobalContext.h"
#include "Context/FunctionContext.h"
#include "cangjie/CHIR/IR/Value/Value.h"

using namespace Cangjie;

class CompileFunction {
public:
    /// Compiles a function and returns its absolute address
    CodeAddress Compile(GlobalContext* context, CHIR::Function* function);

private:
    CodeAddress CompileImpl(FunctionContext* context);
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
    void EmitBody(FunctionContext* context);
    /// Move function return value into function's return address
    void EmitReturnStore(FunctionContext* context);
};
