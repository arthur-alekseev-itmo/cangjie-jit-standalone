#include "CompileInvoke.h"

#include "CallEmission.h"
#include "Codegen/RuntimeCalls.h"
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
void LoadReceiverType(asmjit::x86::Assembler& assembler, const x86::Gp& receiver, const x86::Gp& type) {
    assembler.mov(type, x86::qword_ptr(receiver));
    assembler.shl(type, 16);
    assembler.shr(type, 16);
}

void LoadInterfaceMethod(
    FunctionContext& context,
    const CHIR::Value& receiver,
    uintptr_t interfaceType,
    int32_t slot
) {
    auto& assembler = context.codegen.assembler;
    const auto& bindings = *context.global->runtime.GetBindings();
    const auto receiverRegister = Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, OperandWidth::QWORD);
    MemoryUtils::Move(
        &context,
        context.placement.GetLocation(&receiver),
        receiverRegister,
        OperandWidth::QWORD,
        GPRegisterType::R11
    );
    LoadReceiverType(assembler, x86::rax, x86::rax);

    assembler.sub(x86::rsp, 16);
    const auto savedReceiverType = x86::qword_ptr(x86::rsp);
    assembler.mov(savedReceiverType, x86::rax);
    RuntimeCalls::EmitGetMethodTable(assembler, bindings, x86::rax, interfaceType);
    assembler.mov(x86::rax, x86::qword_ptr(x86::rax, slot * sizeof(uintptr_t)));
    assembler.mov(x86::qword_ptr(x86::rsp, 8), x86::rax);

    RuntimeCalls::EmitGetMethodOuterTypeInfo(assembler, bindings, savedReceiverType, interfaceType, slot);
    assembler.mov(x86::r10, x86::qword_ptr(x86::rsp, 8));
    assembler.add(x86::rsp, 16);
}

void LoadClassMethod(
    asmjit::x86::Assembler& assembler,
    const x86::Gp& receiver,
    const CHIR::ClassDef& introducing,
    int32_t slot,
    size_t methodCount
) {
    LoadReceiverType(assembler, receiver, x86::r11);
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, JitMetadata::TYPE_INFO_INNER_EXTENSIONS_OFFSET));
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, ClassTableOffset(introducing)));
    assembler.mov(x86::r11, x86::qword_ptr(x86::r11, JitMetadata::EXTENSION_FUNCTION_TABLE_OFFSET));
    assembler.mov(
        x86::rax,
        x86::qword_ptr(x86::r11, static_cast<int32_t>((methodCount + slot) * sizeof(uintptr_t)))
    );
    assembler.mov(x86::r10, x86::qword_ptr(x86::r11, slot * sizeof(uintptr_t)));
}
}  // namespace

void CompileInvoke::Compile(
    FunctionContext* context,
    LoweredInstruction& instruction
) {
    const auto& call = static_cast<const CHIR::InvokeBase&>(*instruction.instruction);
    auto& types = context->global->types;
    const auto* introducing = call.GetInstSrcParentCustomTypeOfMethod(types.GetBuilder());
    JIT_CHECKED(introducing && !introducing->IsGenericRelated() && call.GetGenericTypeParams().empty());
    JIT_CHECKED(!introducing->IsAutoEnv() && !introducing->IsLocalRegion(types.GetBuilder()));
    const auto* typeInfo = context->global->runtime.ResolveClass(*introducing);
    const auto& definition = *introducing->GetClassDef();
    const auto& table = definition.GetDefVTable().GetExpectedTypeVTable(*introducing);
    const auto slot = static_cast<int32_t>(call.GetVirtualMethodOffset());
    JIT_ASSERT(slot < table.GetMethodNum());
    const auto signature = LowerSignature(types).RunVirtual(*call.GetMethodType());
    const auto argPlacement = SystemVCallingConvention::GetPlacement(signature);
    const auto args = call.GetArgs();
    if (definition.IsInterface()) {
        LoadInterfaceMethod(*context, *args.front(), reinterpret_cast<uintptr_t>(typeInfo), slot);
    }
    const auto struct_result = CallEmission::PrepareCall(
        context,
        instruction,
        args,
        signature,
        argPlacement
    );
    if (definition.IsClass()) {
        const auto receiver = signature.indirectReturn ? x86::rsi : x86::rdi;
        LoadClassMethod(context->codegen.assembler, receiver, definition, slot, table.GetMethodNum());
    }
    MemoryUtils::Move(
        context,
        Location::GpRegister(x86::rax.id(), GPRegisterType::RAX, OperandWidth::QWORD),
        CallEmission::OutgoingLocation(argPlacement.parameterLocations.back()),
        OperandWidth::QWORD,
        GPRegisterType::RAX
    );
    const auto* handler = call.GetExprKind() == CHIR::ExprKind::TRY_INVOKE
                              ? static_cast<const CHIR::TryInvoke&>(call).GetErrorBlock()
                              : nullptr;
    CallEmission::FinishCall(
        context,
        instruction,
        signature,
        argPlacement,
        x86::r10,
        struct_result,
        handler
    );
}
