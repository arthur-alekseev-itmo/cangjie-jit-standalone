#include "CompileLoad.h"

#include "Codegen/RuntimeCalls.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileLoad::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    auto& load = static_cast<CHIR::Load&>(*instruction->instruction);
    const auto* type = TypeUtils::StripRef(load.GetLocation()->GetType());
    if (type->IsStruct()) {
        const auto& layout = context->global->types.Get(type);
        JIT_ASSERT(layout.size && instruction->defs.size() == 1);
        if (!layout.referenceOffsets.empty()) {
            const auto* address = load.GetLocation();
            const auto localVar = static_cast<const CHIR::LocalVar*>(address);
            const auto isAllocate = localVar->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE;
            JIT_ASSERT(address->IsLocalVar() && isAllocate);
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
