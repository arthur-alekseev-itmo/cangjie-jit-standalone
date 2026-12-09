#pragma once

#include "Runtime/CangjieRuntimeBindings.h"
#include "asmjit/x86.h"

#include <cstddef>
#include <cstdint>

namespace Cangjie::CHIR {
class Block;
class Expression;
}

struct FunctionContext;
class Location;
struct MemoryAddress;

namespace RuntimeCalls {

inline std::size_t EmitCall(asmjit::x86::Assembler& assembler, void* target) {
    namespace x86 = asmjit::x86;
    assembler.mov(x86::r11, reinterpret_cast<uintptr_t>(target));
    const auto callOffset = assembler.offset();
    assembler.call(x86::r11);
    return callOffset;
}

void EmitTrackedCall(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    void* target,
    const Cangjie::CHIR::Block* handler = nullptr
);

void EmitReadRefField(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    const MemoryAddress& from,
    const Location& to
);

void EmitWriteRefField(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    const Location& from,
    const MemoryAddress& to
);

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

inline std::size_t EmitNewObjectCall(
    asmjit::x86::Assembler& assembler,
    const CangjieRuntimeBindings& bindings,
    const void* typeInfo,
    uint32_t size
) {
    namespace x86 = asmjit::x86;
    assembler.mov(x86::rdi, reinterpret_cast<uintptr_t>(typeInfo));
    assembler.mov(x86::esi, size);
    return EmitCall(assembler, bindings.GetNewObject());
}

} // namespace RuntimeCalls
