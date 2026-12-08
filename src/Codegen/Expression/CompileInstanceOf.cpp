#include "CompileInstanceOf.h"

#include "Codegen/RuntimeCalls.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void LoadObjectTypeInfo(asmjit::x86::Assembler& assembler) {
    namespace x86 = asmjit::x86;
    constexpr auto runtimeStateBits = 16;
    assembler.mov(x86::rdi, x86::qword_ptr(x86::rdi));
    assembler.shl(x86::rdi, runtimeStateBits);
    assembler.shr(x86::rdi, runtimeStateBits);
}

} // namespace

void CompileInstanceOf::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    namespace x86 = asmjit::x86;
    constexpr auto scratch = GPRegisterType::R11;
    auto& expression = static_cast<CHIR::InstanceOf&>(*instruction.instruction);
    const auto* type = TypeUtils::StripRef(expression.GetType());
    JIT_ASSERT(type->IsClass());
    auto& runtime = context.global->runtime;
    const auto* targetTypeInfo = runtime.GetPackageLoader().ResolveClass(static_cast<const CHIR::ClassType&>(*type));
    auto& assembler = context.codegen.assembler;
    const auto done = assembler.newLabel();
    const auto& object = context.placement.GetLocation(expression.GetObject());
    const auto argument = Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, OperandWidth::QWORD);
    MemoryUtils::Move(&context, object, argument, OperandWidth::QWORD, scratch);
    assembler.xor_(x86::eax, x86::eax);
    assembler.test(x86::rdi, x86::rdi);
    assembler.jz(done);
    LoadObjectTypeInfo(assembler);
    assembler.mov(x86::rsi, reinterpret_cast<uintptr_t>(targetTypeInfo));
    RuntimeCalls::EmitTrackedCall(context, expression, runtime.GetBindings()->GetIsSubType());
    assembler.bind(done);

    const auto isInstance = Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, OperandWidth::BYTE);
    const auto& result = context.placement.GetLocation(expression.GetResult());
    MemoryUtils::Move(&context, isInstance, result, OperandWidth::BYTE, scratch);
}
