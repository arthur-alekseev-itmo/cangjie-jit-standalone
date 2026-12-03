#include "CompileFunction.h"
#include "SafepointRecorder.h"
#include "Analysis/InterferenceGraph.h"
#include "Analysis/LivenessAnalysis.h"
#include "Codegen/RuntimeCalls.h"
#include "Context/GlobalContext.h"
#include "Utils/AddressUtils.h"
#include "asmjit/x86/x86operand.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Diagnostics/ILogger.h"
#include "Context/FunctionContext.h"
#include "Analysis/ValueNumeration.h"
#include "Analysis/RegAlloc.h"

namespace x86 = asmjit::x86;

CodeAddress CompileFunction::Compile(GlobalContext* context, CHIR::Function* function) {
    const auto signature = LowerSignature(context->types).Run(*function);
    auto numeration = ValueNumerator::Run(function, signature);
    auto liveness = LivenessAnalysis::Run(&numeration, function);
    auto interference = InterferenceGraphBuilder::Run(numeration, liveness);

    auto functionContext = FunctionContext {
        .function = function,
        .global = context,
        .codegen = CodegenContext(context),
        .labels = {},
        .signature = signature,
        .placement = StackRegAlloc(*context, numeration, interference).Run(function),
        .numeration = &numeration,
        .liveness = &liveness,
    };
    context->logger.LogFunctionAnalysis(function, &numeration, &liveness, &functionContext.placement);
    functionContext.labels.entry = functionContext.codegen.assembler.newLabel();
    functionContext.labels.exit = functionContext.codegen.assembler.newLabel();
    
    return CompileImpl(&functionContext);
}

void CompileFunction::EmitPrologue(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    // Default prologue
    assembler.bind(context->labels.entry);
    assembler.push(x86::rbp);
    assembler.mov(x86::rbp, x86::rsp);

    // Leave IP on the stack
    const auto marker = assembler.newLabel();
    assembler.call(marker);
    assembler.bind(marker);

    // Request stack
    constexpr uint32_t STACK_ALIGN = 16;
    constexpr uint32_t STACK_GUARD_TLS_OFFSET = 5 * sizeof(uint64_t);
    constexpr uint32_t ENTRY_CHECK_FRAME_SIZE = 2 * sizeof(uint64_t);
    constexpr uint32_t ENTRY_CHECK_ADJUSTED_SIZE = ENTRY_CHECK_FRAME_SIZE + 2 * sizeof(uint64_t);
    const auto rawStackSize = context->placement.GetStackSize();
    const auto stackSize = AddressUtils::Align(rawStackSize, STACK_ALIGN);
    const auto frameReady = assembler.newLabel();
    assembler.lea(asmjit::x86::rax, asmjit::x86::ptr(asmjit::x86::rbp, -static_cast<int32_t>(stackSize)));
    assembler.cmp(asmjit::x86::rax, asmjit::x86::qword_ptr(asmjit::x86::r15, STACK_GUARD_TLS_OFFSET));
    assembler.ja(frameReady);
    const auto bindings = context->global->runtime.GetBindings();
    RuntimeCalls::EmitStackGrowCall(assembler, *bindings, ENTRY_CHECK_FRAME_SIZE, ENTRY_CHECK_ADJUSTED_SIZE);
    SafepointRecorder::RecordEntryStackGrow(context);
    assembler.add(x86::rsp, ENTRY_CHECK_FRAME_SIZE - sizeof(uint64_t));
    assembler.bind(frameReady);

    EmitSaveRegs(context);
    EmitArgumentStore(context);
}

void CompileFunction::EmitSaveRegs(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitArgumentStore(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitEpilogue(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.exit);
    assembler.push(x86::rbp);
    assembler.mov(x86::rbp, x86::rsp);

    EmitReturnStore(context);
    EmitRestoreRegs(context);
}

void CompileFunction::EmitReturnStore(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitRestoreRegs(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitBody(FunctionContext* context) {
    // TODO
}

CodeAddress CompileFunction::CompileImpl(FunctionContext* context) {
    EmitPrologue(context);
    EmitBody(context);
    EmitEpilogue(context);
    return Publish(context);
}

CodeAddress CompileFunction::Publish(FunctionContext* context) {
    // TODO
    return 0;
}

