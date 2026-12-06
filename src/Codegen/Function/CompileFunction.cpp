#include "CompileFunction.h"
#include <unordered_map>
#include "Codegen/Function/CompileBlock.h"
#include "SafepointRecorder.h"
#include "Analysis/InterferenceGraph.h"
#include "Analysis/LivenessAnalysis.h"
#include "Codegen/RuntimeCalls.h"
#include "Context/GlobalContext.h"
#include "Machine/CallingConvention.h"
#include "Utils/AddressUtils.h"
#include "Utils/BinaryUtils.h"
#include "asmjit/core/operand.h"
#include "asmjit/x86/x86operand.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "Diagnostics/ILogger.h"
#include "Context/FunctionContext.h"
#include "Analysis/ValueNumeration.h"
#include "Analysis/RegAlloc.h"

namespace x86 = asmjit::x86;

constexpr size_t METADATA_PREFIX_SIZE = sizeof(int32_t);
constexpr uint32_t STACK_ALIGN = 16;
constexpr uint32_t STACK_GUARD_TLS_OFFSET = 5 * sizeof(uint64_t);
constexpr uint32_t ENTRY_CHECK_FRAME_SIZE = 2 * sizeof(uint64_t);
constexpr uint32_t ENTRY_CHECK_ADJUSTED_SIZE = ENTRY_CHECK_FRAME_SIZE + 2 * sizeof(uint64_t);

CodeAddress CompileFunction::Compile(GlobalContext* context, CHIR::Function* function) {
    const auto signature = LowerSignature(context->types).Run(*function);
    // TODO: Calculate lowered values for calls that need Boxing
    auto body = LowerBody(function, signature.indirectReturn);
    auto numeration = ValueNumerator::Run(body, signature);
    auto liveness = LivenessAnalysis::Run(numeration, body);
    auto interference = InterferenceGraphBuilder::Run(numeration, liveness);

    auto functionContext = FunctionContext {
        .function = function,
        .global = context,
        .codegen = CodegenContext(context),
        .labels = {},
        .signature = signature,
        .argumentLocations = SystemVCallingConvention::GetPlacement(signature),
        .placement = StackRegAlloc(*context, numeration, interference).Run(body),
        .numeration = &numeration,
        .liveness = &liveness,
    };
    auto errorHandler = EmissionErrorHandler();
    functionContext.codegen.code.setErrorHandler(&errorHandler);
    functionContext.labels.entry = functionContext.codegen.assembler.newLabel();
    functionContext.labels.exit = functionContext.codegen.assembler.newLabel();

    context->logger.LogFunctionAnalysis(function, body, &numeration, &liveness, &functionContext.placement);
    context->logger.ConfigureAsmJitLog(functionContext.codegen.code, function);
    return CompileImpl(&functionContext, body);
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
    const auto rawStackSize = context->placement.GetStackSize();
    const auto stackSize = AddressUtils::Align(rawStackSize, STACK_ALIGN);
    context->metadata.stackMap.frameSize = static_cast<uint32_t>(stackSize);
    const auto frameReady = assembler.newLabel();
    assembler.lea(asmjit::x86::rax, asmjit::x86::ptr(asmjit::x86::rbp, -static_cast<int32_t>(stackSize)));
    assembler.cmp(asmjit::x86::rax, asmjit::x86::qword_ptr(asmjit::x86::r15, STACK_GUARD_TLS_OFFSET));
    assembler.ja(frameReady);
    const auto bindings = context->global->runtime.GetBindings();
    RuntimeCalls::EmitStackGrowCall(assembler, *bindings, ENTRY_CHECK_FRAME_SIZE, ENTRY_CHECK_ADJUSTED_SIZE);
    SafepointRecorder::RecordEntryStackGrow(context);
    assembler.add(x86::rsp, ENTRY_CHECK_FRAME_SIZE - sizeof(uint64_t));
    assembler.bind(frameReady);
    assembler.sub(x86::rsp, stackSize - sizeof(uint64_t));

    // Frame-backed Allocate objects are roots for the full body. Initialize
    // their reference fields before any body safepoint can scan them.
    for (LowValID id = context->numeration->GetLocalOffset(); id < context->numeration->GetValueCount(); ++id) {
        const auto& value = context->numeration->GetValue(id);
        if (value.kind != LoweredValueKind::FRAME_STORAGE) {
            continue;
        }
        const auto& layout = context->global->types.Get(value.storage_type);
        const auto* slot = context->placement.GetLocation(id).AsStack();
        for (auto leaf : layout.referenceOffsets) {
            assembler.mov(x86::qword_ptr(x86::rbp, -static_cast<int32_t>(slot->index + *layout.size - leaf)), 0);
        }
    }

    EmitSaveRegs(context);
    EmitArgumentStore(context);
}

void CompileFunction::EmitSaveRegs(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitEpilogue(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    assembler.bind(context->labels.exit);
    EmitReturnStore(context);
    EmitRestoreRegs(context);
    assembler.mov(x86::rsp, x86::rbp);
    assembler.pop(x86::rbp);
    assembler.ret();
}

void CompileFunction::EmitRestoreRegs(FunctionContext* context) {
    // TODO
}

void CompileFunction::EmitBody(FunctionContext* context, LoweredFunctionBody& body) {
    auto& assembler = context->codegen.assembler;
    auto& labels = context->labels.blocks;
    labels.reserve(body.blocks.size());
    for (LoweredBlockID id = 0; id < body.blocks.size(); ++id) {
        labels.push_back(assembler.newLabel());
    }
    assembler.jmp(labels[body.entrypoint]);

    CompileBlock compiler;
    for (LoweredBlockID id = 0; id < body.blocks.size(); ++id) {
        compiler.Compile(context, id, body.blocks[id]);
    }
}

CodeAddress CompileFunction::CompileImpl(FunctionContext* context, LoweredFunctionBody& body) {
    context->codegen.assembler.embedUInt32(0);
    EmitPrologue(context);
    EmitBody(context, body);
    EmitEpilogue(context);
    return Publish(context);
}

CodeAddress CompileFunction::Publish(FunctionContext* context) {
    auto& assembler = context->codegen.assembler;
    auto& metadata = context->metadata;
    const auto codeEnd = assembler.offset();
    metadata.codeSize = static_cast<uint32_t>(BinaryUtils::Relative32(METADATA_PREFIX_SIZE, codeEnd));

    assembler.align(asmjit::AlignMode::kData, METADATA_PREFIX_SIZE);
    const auto link = BinaryUtils::Relative32(0, assembler.offset());
    const auto descriptor = metadata.Serialize(context->global->runtime.IsStackGrowthEnabled(), {});
    assembler.embed(descriptor.data(), descriptor.size());

    const auto imageEnd = assembler.offset();
    assembler.setOffset(0);
    assembler.embedUInt32(static_cast<uint32_t>(link));
    assembler.setOffset(imageEnd);

    void* base = nullptr;
    context->global->asmjitRuntime.add(&base, &context->codegen.code);
    metadata.entry = reinterpret_cast<CodeAddress>(base) + METADATA_PREFIX_SIZE;
    return metadata.entry;
}

