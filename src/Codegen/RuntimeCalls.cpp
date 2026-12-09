#include "RuntimeCalls.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "Machine/MemoryUtils.h"

namespace {

namespace x86 = asmjit::x86;
constexpr auto refWidth = OperandWidth::QWORD;
constexpr auto scratch = GPRegisterType::R11;

} // namespace

void RuntimeCalls::EmitTrackedCall(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    void* target,
    const Cangjie::CHIR::Block* handler
) {
    const auto callOffset = EmitCall(context.codegen.assembler, target);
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
