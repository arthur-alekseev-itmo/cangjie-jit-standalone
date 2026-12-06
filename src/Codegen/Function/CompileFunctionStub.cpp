#include "CompileFunctionStub.h"

#include "Codegen/Function/CompileFunction.h"
#include "PublishFunction.h"
#include "Context/GlobalContext.h"
#include "JitAssert.h"
#include "asmjit/x86.h"

#include <exception>

namespace {
using namespace asmjit;
using namespace asmjit::x86;
constexpr uint32_t FRAME_SIZE = 192;
constexpr Gp ARGUMENT_REGS[] = {rdi, rsi, rdx, rcx, r8, r9};
constexpr int32_t GP_SLOT_START = 16;
constexpr int32_t SIMD_SLOT_START = 72;
constexpr uint32_t SIMD_ARG_COUNT = 8;

CodeAddress Resolve(GlobalContext* context, FunctionEntry* entry) noexcept {
    try {
        return context->functions.Resolve(*context, *entry);
    } catch (const std::exception& error) {
        std::fprintf(stderr, "JIT lazy compilation failed: %s\n", error.what());
    } catch (...) {
        std::fputs("JIT lazy compilation failed\n", stderr);
    }
    std::abort();
}

void TransferArguments(Assembler& assembler, bool save) {
    for (uint32_t i = 0; i < sizeof(ARGUMENT_REGS) / sizeof(*ARGUMENT_REGS); ++i) {
        const auto slot = qword_ptr(rbp, -GP_SLOT_START - static_cast<int32_t>(i) * 8);
        if (save) {
            assembler.mov(slot, ARGUMENT_REGS[i]);
        } else {
            assembler.mov(ARGUMENT_REGS[i], slot);
        }
    }
    for (uint32_t i = 0; i < SIMD_ARG_COUNT; ++i) {
        const auto slot = xmmword_ptr(rbp, -SIMD_SLOT_START - static_cast<int32_t>(i) * 16);
        if (save) {
            assembler.movdqu(slot, xmm(i));
        } else {
            assembler.movdqu(xmm(i), slot);
        }
    }
}

uint32_t EmitStub(Assembler& assembler, GlobalContext& context, FunctionEntry& entry) {
    const auto slow = assembler.newLabel();
    assembler.mov(r11, reinterpret_cast<CodeAddress>(&entry.target));
    assembler.mov(r11, qword_ptr(r11));
    assembler.test(r11, r11);
    assembler.jz(slow);
    assembler.jmp(r11);
    assembler.bind(slow);

    assembler.push(rbp);
    assembler.mov(rbp, rsp);
    const auto marker = assembler.newLabel();
    assembler.call(marker);
    assembler.bind(marker);
    assembler.sub(rsp, FRAME_SIZE - sizeof(uint64_t));
    TransferArguments(assembler, true);

    assembler.mov(rdi, reinterpret_cast<CodeAddress>(&context));
    assembler.mov(rsi, reinterpret_cast<CodeAddress>(&entry));
    assembler.mov(rax, reinterpret_cast<CodeAddress>(&Resolve));
    assembler.push(rax);
    assembler.push(0);
    assembler.mov(rax, reinterpret_cast<CodeAddress>(context.runtime.GetBindings()->GetCangjieToNativeStub()));
    assembler.call(rax);
    // C2N removes its two setup words. The caller's stack arguments never move.
    const auto resume = static_cast<uint32_t>(assembler.offset() - PublishFunction::PREFIX_SIZE);
    assembler.mov(r11, rax);
    TransferArguments(assembler, false);
    assembler.mov(rsp, rbp);
    assembler.pop(rbp);
    assembler.jmp(r11);
    return resume;
}
} // namespace

CodeAddress CompileFunctionStub::Compile(GlobalContext& context, FunctionEntry& entry) {
    CodegenContext codegen(&context);
    JIT_ASSERT(codegen.error == asmjit::kErrorOk);
    EmissionErrorHandler error_handler;
    codegen.code.setErrorHandler(&error_handler);
    auto& assembler = codegen.assembler;
    assembler.embedUInt32(0);

    JitMetadata::FunctionMetadata metadata{};
    const auto resume = EmitStub(assembler, context, entry);
    metadata.stackMap.frameSize = FRAME_SIZE;
    auto& point = metadata.stackMap.safepoints.emplace_back();
    point.resumePC = resume;
    const auto* return_type = entry.function->GetFuncType()->GetReturnType();
    // The hidden result pointer points into the caller's stack.
    if (context.runtime.IsStackGrowthEnabled() && (return_type->IsUnit() || return_type->IsStruct())) {
        point.stackPointers.push_back(JitMetadata::FrameSlot{-GP_SLOT_START});
    }
    return PublishFunction::Publish(context, codegen, metadata);
}
