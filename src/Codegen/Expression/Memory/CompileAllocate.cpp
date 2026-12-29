#include "CompileAllocate.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Codegen/RuntimeCalls.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Terminator.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"

namespace {

namespace x86 = asmjit::x86;
constexpr auto scratch = GPRegisterType::R11;

uint32_t GetObjectAllocationSize(const CangjieRuntimeBindings& bindings, const void* typeInfo) {
    using InstanceSize = uint32_t (*)(const void*);
    const auto payload = reinterpret_cast<InstanceSize>(bindings.GetTypeInstanceSize())(typeInfo);
    const auto size = ((uint64_t{payload} + 7) & ~uint64_t{7}) + 8;
    JIT_CHECKED(size <= UINT32_MAX);
    return static_cast<uint32_t>(size);
}

void CompileClassAllocation(FunctionContext* context, CHIR::AllocateBase& allocation, const Location& result) {
    const auto& type = static_cast<const CHIR::ClassType&>(*allocation.GetType());
    JIT_ASSERT(!type.IsGenericRelated() && !type.IsLocalRegion(context->global->types.GetBuilder()) && !type.IsAutoEnv());
    JIT_ASSERT(!type.GetClassDef()->GetFinalizer() && !type.GetClassDef()->IsAbstract());
    auto& runtime = context->global->runtime;
    const auto* typeInfo = runtime.ResolveClass(type);
    const auto& bindings = *runtime.GetBindings();
    const auto size = GetObjectAllocationSize(bindings, typeInfo);
    const auto callOffset = RuntimeCalls::EmitNewObjectCall(context->codegen.assembler, bindings, typeInfo, size);
    const auto* handler = allocation.GetExprKind() == CHIR::ExprKind::TRY_ALLOCATE
        ? static_cast<const CHIR::TryAllocate&>(allocation).GetErrorBlock() : nullptr;
    ExceptionEmission::RecordCall(*context, callOffset, handler);
    SafepointRecorder::Record(context, &allocation);
    MemoryUtils::Move(context, Location::GpRegister(0, GPRegisterType::RAX, OperandWidth::QWORD),
        result, OperandWidth::QWORD, scratch);
}

void CompileIndirectReturnAllocation(
    FunctionContext* context, const CHIR::AllocateBase& allocation, const Location& result
) {
    JIT_ASSERT(context->signature.indirectReturn && allocation.GetResult() == context->function->GetReturnValue());
    const auto& returnBuffer = context->placement.GetLocation(context->numeration->GetParamId(0));
    MemoryUtils::Move(context, returnBuffer, result, OperandWidth::QWORD, scratch);
}

void CompileStackAllocation(
    FunctionContext* context, const CHIR::AllocateBase& allocation, const Location& storage, const Location& result
) {
    const auto& layout = context->global->types.GetValueLayout(allocation.GetType());
    JIT_ASSERT(layout.size && layout.alignment);
    const auto size = *layout.size ? *layout.size : *layout.alignment;
    context->codegen.assembler.lea(x86::r11, x86::ptr(x86::rbp, MemoryUtils::FrameDisplacement(storage, size)));
    MemoryUtils::Move(context, Location::GpRegister(x86::r11.id(), scratch, OperandWidth::QWORD),
        result, OperandWidth::QWORD, scratch);
}

} // namespace

void CompileAllocate::Compile(FunctionContext* context, LoweredInstruction* apply) {
    auto& allocation = static_cast<CHIR::AllocateBase&>(*apply->instruction);
    const auto& numeration = *context->numeration;
    auto& placement = context->placement;
    const auto& result = placement.GetLocation(numeration.GetBodyId(apply->defs.back()));
    if (allocation.GetType()->IsClass()) {
        CompileClassAllocation(context, allocation, result);
        return;
    }

    JIT_ASSERT(allocation.GetExprKind() == CHIR::ExprKind::ALLOCATE);
    if (apply->defs.size() == 1) {
        CompileIndirectReturnAllocation(context, allocation, result);
        return;
    }

    JIT_ASSERT(apply->defs.size() == 2);
    const auto& storage = placement.GetLocation(numeration.GetBodyId(apply->defs.front()));
    CompileStackAllocation(context, allocation, storage, result);
}
