#pragma once

#include "Runtime/CangjieRuntimeBindings.h"
#include "asmjit/x86.h"

#include <cstdint>

namespace RuntimeCalls {

inline void EmitStackGrowCall(
    asmjit::x86::Assembler& assembler,
    const CangjieRuntimeBindings& bindings,
    uint32_t entryCheckFrameSize,
    uint64_t entryCheckAdjustedSize
) {
    namespace x86 = asmjit::x86;
    assembler.sub(x86::rsp, entryCheckFrameSize - sizeof(uint64_t));
    assembler.mov(x86::rax, entryCheckAdjustedSize);
    assembler.mov(x86::r11, reinterpret_cast<uintptr_t>(bindings.GetStackGrowStub()));
    assembler.call(x86::r11);
}

} // namespace RuntimeCalls
