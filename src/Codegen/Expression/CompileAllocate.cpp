#include "CompileAllocate.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"

void CompileAllocate::Compile(FunctionContext* context, LoweredInstruction* apply) {
    const auto& allocation = static_cast<const CHIR::AllocateBase&>(*apply->instruction);

    const auto& numeration = *context->numeration;
    auto& placement = context->placement;
    const auto& result = placement.GetLocation(numeration.GetBodyId(apply->defs.back()));
    constexpr auto scratch = GPRegisterType::R11;
    auto& assembler = context->codegen.assembler;
    namespace x86 = asmjit::x86;
    if (allocation.GetType()->IsClass()) {
        const auto& type = static_cast<const CHIR::ClassType&>(*allocation.GetType());
        JIT_ASSERT(!type.IsGenericRelated() && !type.IsLocalRegion() && !type.IsAutoEnv() &&
            !type.GetClassDef()->GetFinalizer());
        auto& runtime = context->global->runtime;
        const auto* info = runtime.GetPackageLoader().ResolveClass(type);
        const auto* bindings = runtime.GetBindings();
        using InstanceSize = uint32_t (*)(const void*);
        const auto payload = reinterpret_cast<InstanceSize>(bindings->GetTypeInstanceSize())(info);
        const auto size = ((uint64_t{payload} + 7) & ~uint64_t{7}) + 8;
        JIT_CHECKED(size <= UINT32_MAX);
        assembler.mov(x86::rdi, reinterpret_cast<uintptr_t>(info));
        assembler.mov(x86::esi, static_cast<uint32_t>(size));
        assembler.mov(x86::r11, reinterpret_cast<uintptr_t>(bindings->GetNewObject()));
        const auto begin = assembler.offset();
        assembler.call(x86::r11);
        const auto* handler = allocation.GetExprKind() == CHIR::ExprKind::TRY_ALLOCATE
            ? static_cast<const CHIR::TryAllocate&>(allocation).GetErrorBlock() : nullptr;
        ExceptionEmission::RecordCall(*context, begin, handler);
        SafepointRecorder::Record(context, apply->instruction);
        MemoryUtils::Move(context, Location::GpRegister(0, GPRegisterType::RAX, OperandWidth::QWORD),
            result, OperandWidth::QWORD, scratch);
        return;
    }

    JIT_ASSERT(allocation.GetExprKind() == CHIR::ExprKind::ALLOCATE);

    if (apply->defs.size() == 1) {
        JIT_ASSERT(context->signature.indirectReturn && allocation.GetResult() == context->function->GetReturnValue());
        MemoryUtils::Move(context, placement.GetLocation(numeration.GetParamId(0)), result, OperandWidth::QWORD, scratch);
        return;
    }

    JIT_ASSERT(apply->defs.size() == 2);
    const auto storage_id = numeration.GetBodyId(apply->defs.front());
    const auto& layout = context->global->types.Get(allocation.GetType());
    JIT_ASSERT(layout.size && layout.alignment);
    const auto size = *layout.size ? *layout.size : *layout.alignment;
    assembler.lea(x86::r11, x86::ptr(x86::rbp, MemoryUtils::FrameDisplacement(placement.GetLocation(storage_id), size)));
    MemoryUtils::Move(
        context,
        Location::GpRegister(x86::r11.id(), scratch, OperandWidth::QWORD),
        result,
        OperandWidth::QWORD,
        scratch
    );
}
