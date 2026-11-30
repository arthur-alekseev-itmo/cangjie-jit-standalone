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
    void EmitPrologue(FunctionContext* context);
    void EmitEpilogue(FunctionContext* context);
    CodeAddress CompileImpl(FunctionContext* context);
    void EmitBody(FunctionContext* context);
};
