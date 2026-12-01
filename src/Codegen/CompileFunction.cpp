#include "CompileFunction.h"
#include "Analysis/InterferenceGraph.h"
#include "Analysis/LivenessAnalysis.h"
#include "Context/GlobalContext.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Context/FunctionContext.h"
#include "Analysis/ValueNumeration.h"
#include "Analysis/RegAlloc.h"


CodeAddress CompileFunction::Compile(GlobalContext* context, CHIR::Function* function) {
    auto numeration = ValueNumerator::Run(function);
    auto liveness = LivenessAnalysis::Run(&numeration, function);
    auto interference = InterferenceGraphBuilder::Run(numeration, liveness);
    auto locations = StackRegAlloc(*context, numeration, interference).Run(function);

    auto functionContext = FunctionContext {
        .function = function,
        .global = context,
        .codegen = CodegenContext(context),
    };
    
    return CompileImpl(&functionContext);
}

CodeAddress CompileFunction::CompileImpl(FunctionContext* context) {
    // TODO: cont from here
    return 0;
}
