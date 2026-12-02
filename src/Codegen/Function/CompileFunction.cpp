#include "CompileFunction.h"
#include "Analysis/InterferenceGraph.h"
#include "Analysis/LivenessAnalysis.h"
#include "Context/GlobalContext.h"
#include "asmjit/x86/x86operand.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Context/FunctionContext.h"
#include "Analysis/ValueNumeration.h"
#include "Analysis/RegAlloc.h"

namespace x86 = asmjit::x86;

CodeAddress CompileFunction::Compile(GlobalContext* context, CHIR::Function* function) {

    auto functionContext = FunctionContext {
        .function = function,
        .global = context,
        .codegen = CodegenContext(context),
        .labels = {},
        .signature = LowerSignature(context->types).Run(*function),
        .placement = std::nullopt,
    };
    auto numeration = ValueNumerator::Run(function, functionContext.signature);
    auto liveness = LivenessAnalysis::Run(&numeration, function);
    auto interference = InterferenceGraphBuilder::Run(numeration, liveness);
    functionContext.placement.emplace(
        StackRegAlloc(*context, numeration, interference).Run(function));

    functionContext.labels.entry = functionContext.codegen.assembler.newLabel();
    functionContext.labels.exit = functionContext.codegen.assembler.newLabel();
    
    return CompileImpl(&functionContext);
}

void CompileFunction::EmitPrologue(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.entry);
    assembler.push(x86::rbp);
    assembler.mov(x86::rbp, x86::rsp);

    EmitSaveRegs(context);
    EmitArgumentStore(context);
}

void CompileFunction::EmitEpilogue(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.exit);
    assembler.push(x86::rbp);
    assembler.mov(x86::rbp, x86::rsp);

    EmitReturnStore(context);
    EmitRestoreRegs(context);
}


CodeAddress CompileFunction::CompileImpl(FunctionContext* context) {
    EmitPrologue(context);
    EmitBody(context);
    EmitEpilogue(context);
    return Publish(context);
}

