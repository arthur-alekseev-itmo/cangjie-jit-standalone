#include "CompileException.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"

namespace {
namespace x86 = asmjit::x86;
constexpr auto SCRATCH = GPRegisterType::R11;

void LoadArgument(FunctionContext& context, CHIR::Value* value) {
    MemoryUtils::Move(&context, context.placement.GetLocation(value),
        Location::GpRegister(x86::rdi.id(), GPRegisterType::RDI, OperandWidth::QWORD), OperandWidth::QWORD, SCRATCH);
}

void StoreResult(FunctionContext& context, const CHIR::Expression& expression, OperandWidth width) {
    MemoryUtils::Move(&context, Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, width),
        context.placement.GetLocation(expression.GetResult()), width, SCRATCH);
}

void EmitRuntimeCall(FunctionContext& context, CHIR::Expression& expression, void* target,
    const CHIR::Block* handler = nullptr) {
    auto& assembler = context.codegen.assembler;
    assembler.mov(x86::r11, reinterpret_cast<uintptr_t>(target));
    const auto begin = assembler.offset();
    assembler.call(x86::r11);
    ExceptionEmission::RecordCall(context, begin, handler);
    SafepointRecorder::Record(&context, &expression);
}

void CompileInstanceOf(FunctionContext& context, CHIR::InstanceOf& expression) {
    const auto* type = TypeUtils::StripRef(expression.GetType());
    JIT_ASSERT(type->IsClass());
    auto& runtime = context.global->runtime;
    const auto* info = runtime.GetPackageLoader().ResolveClass(static_cast<const CHIR::ClassType&>(*type));
    auto& assembler = context.codegen.assembler;
    const auto done = assembler.newLabel();
    LoadArgument(context, expression.GetObject());
    assembler.xor_(x86::eax, x86::eax);
    assembler.test(x86::rdi, x86::rdi);
    assembler.jz(done);
    // The upper 16 bits of the object header are runtime state, not TypeInfo.
    assembler.mov(x86::rdi, x86::qword_ptr(x86::rdi));
    assembler.shl(x86::rdi, 16);
    assembler.shr(x86::rdi, 16);
    assembler.mov(x86::rsi, reinterpret_cast<uintptr_t>(info));
    EmitRuntimeCall(context, expression, runtime.GetBindings()->GetIsSubType());
    assembler.bind(done);
    StoreResult(context, expression, OperandWidth::BYTE);
}
} // namespace

void CompileException::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    auto& expression = *instruction.instruction;
    auto* bindings = context.global->runtime.GetBindings();
    switch (expression.GetExprKind()) {
        case CHIR::ExprKind::GET_EXCEPTION:
            EmitRuntimeCall(context, expression, bindings->GetExceptionWrapper());
            StoreResult(context, expression, OperandWidth::QWORD);
            return;
        case CHIR::ExprKind::INTRINSIC:
        case CHIR::ExprKind::TRY_INTRINSIC: {
            auto& intrinsic = static_cast<CHIR::IntrinsicBase&>(expression);
            JIT_CHECKED(intrinsic.GetIntrinsicKind() == CHIR::IntrinsicKind::BEGIN_CATCH);
            const auto* handler = intrinsic.GetExprKind() == CHIR::ExprKind::TRY_INTRINSIC
                ? static_cast<CHIR::TryIntrinsic&>(intrinsic).GetErrorBlock() : nullptr;
            LoadArgument(context, intrinsic.GetOperand(0));
            EmitRuntimeCall(context, intrinsic, bindings->GetPostThrowException(), handler);
            StoreResult(context, intrinsic, OperandWidth::QWORD);
            return;
        }
        case CHIR::ExprKind::INSTANCEOF:
            CompileInstanceOf(context, static_cast<CHIR::InstanceOf&>(expression));
            return;
        case CHIR::ExprKind::CLASS_STATIC_CAST: {
            auto& cast = static_cast<CHIR::ClassStaticCast&>(expression);
            JIT_ASSERT(cast.GetSourceType()->IsRef() && cast.GetTargetType()->IsRef());
            MemoryUtils::Move(&context, context.placement.GetLocation(cast.GetSourceValue()),
                context.placement.GetLocation(cast.GetResult()), OperandWidth::QWORD, SCRATCH);
            return;
        }
        case CHIR::ExprKind::RAISE_EXCEPTION: {
            auto& raise = static_cast<CHIR::RaiseException&>(expression);
            JIT_ASSERT(raise.GetExceptionValue()->GetType()->IsRef());
            LoadArgument(context, raise.GetExceptionValue());
            EmitRuntimeCall(context, raise, bindings->GetThrowException(), raise.GetExceptionBlock());
            context.codegen.assembler.ud2();
            return;
        }
        default:
            JIT_FAIL("unsupported exception instruction");
    }
}
