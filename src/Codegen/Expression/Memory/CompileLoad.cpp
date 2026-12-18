#include "CompileLoad.h"

#include "Codegen/RuntimeCalls.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void LoadOptionField(
    FunctionContext& context, CHIR::Load& load, const CHIR::GetElementRef& field, const CHIR::Type* type
) {
    namespace x86 = asmjit::x86;
    const auto access = MemoryUtils::ResolveFieldAccess(&context, *field.GetBase(), field.GetPath());
    JIT_ASSERT(access && access->isManaged);
    const auto& layout = context.global->types.Get(type);
    const auto& result = context.placement.GetLocation(load.GetResult());
    const auto payloadOffset = layout.fields[1].offset;
    const auto payload = MemoryUtils::FrameField(result, *layout.size, payloadOffset, sizeof(uintptr_t));
    RuntimeCalls::EmitReadRefField(context, load, access->memory.address, payload);

    auto& assembler = context.codegen.assembler;
    const auto reference = MemoryUtils::FrameDisplacement(result, *layout.size, payloadOffset);
    const auto tag = MemoryUtils::FrameDisplacement(result, *layout.size, layout.fields[0].offset);
    assembler.cmp(x86::qword_ptr(x86::rbp, reference), 0);
    assembler.setz(x86::byte_ptr(x86::rbp, tag));
}

} // namespace

void CompileLoad::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    auto& load = static_cast<CHIR::Load&>(*instruction->instruction);
    const auto* type = TypeUtils::StripRef(load.GetLocation()->GetType());
    if (const auto* field = GetRematerializedFieldAddress(*load.GetLocation());
        field && TypeUtils::ClassOptionPayload(type)) {
        LoadOptionField(*context, load, *field, type);
        return;
    }
    if (type->IsStruct() || type->IsEnum()) {
        const auto& layout = context->global->types.Get(type);
        JIT_ASSERT(layout.size && instruction->defs.size() == 1);
        if (!layout.referenceOffsets.empty()) {
            const auto* address = load.GetLocation();
            JIT_ASSERT(address->IsLocalVar() &&
                static_cast<const CHIR::LocalVar*>(address)->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE);
        }
        auto& placement = context->placement;
        const auto result = context->numeration->GetBodyId(instruction->defs.front());
        MemoryUtils::CopyFromAddress(
            context,
            placement.GetLocation(load.GetLocation()),
            placement.GetLocation(result),
            *layout.size
        );
        return;
    }
    const auto access = MemoryUtils::ResolveAccess(context, *load.GetLocation());
    if (!access) {
        return;
    }
    JIT_ASSERT(instruction->defs.size() == 1);
    auto& placement = context->placement;
    const auto result = context->numeration->GetBodyId(instruction->defs.front());
    const auto& to = placement.GetLocation(result);
    const auto& [from, width] = access->memory;
    if (access->isManaged) {
        RuntimeCalls::EmitReadRefField(*context, load, from, to);
        return;
    }
    MemoryUtils::Load(context, from, to, width, GPRegisterType::R11);
}
