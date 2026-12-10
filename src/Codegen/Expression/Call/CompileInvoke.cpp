#include "CompileInvoke.h"

#include "CallEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"

namespace {
namespace x86 = asmjit::x86;

int32_t ClassTableOffset(const CHIR::ClassDef& introducing) {
    int32_t index = 0;
    for (auto* parent = introducing.GetSuperClassDef(); parent && !parent->GetType()->IsAny();
         parent = parent->GetSuperClassDef()) {
        ++index;
    }
    return index * sizeof(uintptr_t);
}
}  // namespace

void CompileInvoke::Compile(
    FunctionContext* context,
    LoweredInstruction& instruction
) {
    const auto& call = static_cast<const CHIR::InvokeBase&>(*instruction.instruction);
    auto& types = context->global->types;
    const auto* introducing = call.GetInstSrcParentCustomTypeOfMethod(types.GetBuilder());
    JIT_CHECKED(introducing && introducing->GetClassDef()->IsClass());
    JIT_CHECKED(!introducing->IsGenericRelated() && call.GetGenericTypeParams().empty());
    JIT_CHECKED(!introducing->IsAutoEnv() && !introducing->IsLocalRegion());
    context->global->runtime.ResolveClass(*introducing);
    const auto& table = introducing->GetClassDef()->GetDefVTable().GetExpectedTypeVTable(*introducing);
    const auto slot = call.GetVirtualMethodOffset();
    JIT_ASSERT(slot < table.GetMethodNum());
    const auto signature = LowerSignature(types).RunVirtual(*call.GetMethodType());
    const auto argPlacement = SystemVCallingConvention::GetPlacement(signature);
    const auto args = call.GetArgs();
    const auto struct_result = CallEmission::PrepareCall(
        context,
        instruction,
        args,
        signature,
        argPlacement
    );
    const auto receiver = signature.indirectReturn ? x86::rsi : x86::rdi;
    auto& assembler = context->codegen.assembler;
    assembler.mov(x86::r11, x86::qword_ptr(receiver));
    assembler.shl(x86::r11, 16);
    assembler.shr(x86::r11, 16);
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, JitMetadata::TYPE_INFO_INNER_EXTENSIONS_OFFSET));
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, ClassTableOffset(*introducing->GetClassDef())));
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, JitMetadata::EXTENSION_FUNCTION_TABLE_OFFSET));
    assembler.mov(
        x86::rax,
        x86::qword_ptr(x86::r11, static_cast<int32_t>((table.GetMethodNum() + slot) * sizeof(uintptr_t)))
    );
    MemoryUtils::Move(
        context,
        Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, OperandWidth::QWORD),
        CallEmission::OutgoingLocation(argPlacement.parameterLocations.back()),
        OperandWidth::QWORD,
        GPRegisterType::RAX
    );
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, static_cast<int32_t>(slot * sizeof(uintptr_t))));
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_INVOKE
                              ? static_cast<const CHIR::TryInvoke&>(call).GetErrorBlock()
                              : nullptr;
    CallEmission::FinishCall(
        context,
        instruction,
        signature,
        argPlacement,
        x86::r11,
        struct_result,
        handler
    );
}
