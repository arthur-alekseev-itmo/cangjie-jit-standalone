#include "CompileAllocate.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileAllocate::Compile(FunctionContext* context, LoweredInstruction* apply) {
    const auto& allocation = static_cast<const CHIR::Allocate&>(*apply->instruction);
    if (allocation.GetType()->IsClass()) {
        JIT_FAIL("TODO: Class alloc");
    }

    const auto& numeration = *context->numeration;
    auto& placement = context->placement;
    const auto& result = placement.GetLocation(numeration.GetBodyId(apply->defs.back()));
    constexpr auto scratch = GPRegisterType::R11;

    if (apply->defs.size() == 1) {
        JIT_CHECKED(context->signature.indirectReturn && allocation.GetResult() == context->function->GetReturnValue());
        MemoryUtils::Move(context, placement.GetLocation(numeration.GetParamId(0)), result, OperandWidth::QWORD, scratch);
        return;
    }

    JIT_CHECKED(apply->defs.size() == 2);
    const auto storage_id = numeration.GetBodyId(apply->defs.front());
    const auto* slot = placement.GetLocation(storage_id).AsStack();
    const auto& layout = context->global->types.Get(allocation.GetType());
    JIT_CHECKED(slot && slot->base == Location::StackBase::Frame && layout.size && layout.alignment);
    const auto size = *layout.size ? *layout.size : *layout.alignment;
    auto& assembler = context->codegen.assembler;
    namespace x86 = asmjit::x86;
    assembler.lea(x86::r11, x86::ptr(x86::rbp, -static_cast<int32_t>(slot->index + size)));
    MemoryUtils::Move(
        context,
        Location::GpRegister(x86::r11.id(), scratch, OperandWidth::QWORD),
        result,
        OperandWidth::QWORD,
        scratch
    );
}
