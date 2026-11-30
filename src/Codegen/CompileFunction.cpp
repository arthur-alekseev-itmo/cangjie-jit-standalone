#include "CompileFunction.h"
#include "Analysis/LivenessAnalysis.h"
#include "Context/GlobalContext.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Context/FunctionContext.h"
#include "Analysis/ValueNumeration.h"
#include "Analysis/RegAlloc.h"


CodeAddress CompileFunction::Compile(GlobalContext* context, CHIR::Function* function) {
    auto numeration = ValueNumerator::Run(function);
    auto liveness = LivenessAnalysis::Run(&numeration, function);
    auto locations = RegAlloc::Run(numeration, liveness);

    auto functionContext = FunctionContext {
        .function = function,
        .global = context,
        .codegen = CodegenContext(context),
    };
    
    return CompileImpl(&functionContext);
}

CodeAddress CompileFunction::CompileImpl(FunctionContext* context) {
    
}
