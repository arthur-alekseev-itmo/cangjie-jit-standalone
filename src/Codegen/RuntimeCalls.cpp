#include "RuntimeCalls.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "Machine/MemoryUtils.h"

namespace {

namespace x86 = asmjit::x86;
constexpr auto refWidth = OperandWidth::QWORD;
constexpr auto scratch = GPRegisterType::R11;

std::size_t EmitPreparedCall(asmjit::x86::Assembler& assembler, void* target) {
    assembler.mov(x86::r11, reinterpret_cast<uintptr_t>(target));
    const auto callOffset = assembler.offset();
    assembler.call(x86::r11);
    return callOffset;
}

} // namespace

void RuntimeCalls::EmitGetMethodTable(
    asmjit::x86::Assembler& assembler,
    const CangjieRuntimeBindings& bindings,
    const x86::Gp& receiverType,
    uintptr_t interfaceType
) {
    assembler.mov(x86::rdi, receiverType);
    assembler.mov(x86::rsi, interfaceType);
    EmitPreparedCall(assembler, bindings.GetMethodTable());
}

void RuntimeCalls::EmitGetMethodOuterTypeInfo(
    asmjit::x86::Assembler& assembler,
    const CangjieRuntimeBindings& bindings,
    const x86::Mem& receiverType,
    uintptr_t interfaceType,
    int32_t slot
) {
    assembler.mov(x86::rdi, receiverType);
    assembler.mov(x86::rsi, interfaceType);
    assembler.mov(x86::edx, slot);
    EmitPreparedCall(assembler, bindings.GetMethodOuterTypeInfo());
}

std::size_t RuntimeCalls::EmitNewObjectCall(
    asmjit::x86::Assembler& assembler,
    const CangjieRuntimeBindings& bindings,
    const void* typeInfo,
    uint32_t size
) {
    assembler.mov(x86::rdi, reinterpret_cast<uintptr_t>(typeInfo));
    assembler.mov(x86::esi, size);
    return EmitPreparedCall(assembler, bindings.GetNewObject());
}

void RuntimeCalls::EmitTrackedCall(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    void* target,
    const Cangjie::CHIR::Block* handler
) {
    const auto callOffset = EmitPreparedCall(context.codegen.assembler, target);
    ExceptionEmission::RecordCall(context, callOffset, handler);
    SafepointRecorder::Record(&context, &expression);
}

void RuntimeCalls::EmitReadRefField(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    const MemoryAddress& from,
    const Location& to
) {
    const auto owner = Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, refWidth);
    MemoryUtils::Move(&context, from.base, owner, refWidth, scratch);
    context.codegen.assembler.lea(x86::rsi, x86::ptr(x86::rdi, from.displacement));
    EmitTrackedCall(context, expression, context.global->runtime.GetBindings()->GetReadRefField());
    const auto result = Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, refWidth);
    MemoryUtils::Move(&context, result, to, refWidth, scratch);
}

void RuntimeCalls::EmitWriteRefField(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    const Location& from,
    const MemoryAddress& to
) {
    const auto value = Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, refWidth);
    const auto owner = Location::GpRegister(x86::rsi.id(), GPRegisterType::RSI, refWidth);
    MemoryUtils::Move(&context, from, value, refWidth, scratch);
    MemoryUtils::Move(&context, to.base, owner, refWidth, scratch);
    context.codegen.assembler.lea(x86::rdx, x86::ptr(x86::rsi, to.displacement));
    EmitTrackedCall(context, expression, context.global->runtime.GetBindings()->GetWriteRefField());
}
