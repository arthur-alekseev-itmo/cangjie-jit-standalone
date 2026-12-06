#include "CompileLoad.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileLoad::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& load = static_cast<const CHIR::Load&>(*instruction->instruction);
    const auto* type = TypeUtils::StripRef(load.GetLocation()->GetType());
    if (type->IsStruct()) {
        const auto& layout = context->global->types.Get(type);
        JIT_ASSERT(layout.size && instruction->defs.size() == 1);
        if (!layout.referenceOffsets.empty()) {
            const auto* address = load.GetLocation();
            JIT_ASSERT(address->IsLocalVar() &&
                        static_cast<const CHIR::LocalVar*>(address)->GetExpr()->GetExprKind() ==
                            CHIR::ExprKind::ALLOCATE);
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
    const auto width = MemoryUtils::GetScalarMemoryWidth(context, *load.GetLocation());
    if (!width) {
        return;
    }
    JIT_ASSERT(instruction->defs.size() == 1);
    auto& placement = context->placement;
    const auto result = context->numeration->GetBodyId(instruction->defs.front());
    MemoryUtils::Load(
        context,
        placement.GetLocation(load.GetLocation()),
        placement.GetLocation(result),
        *width,
        GPRegisterType::R11
    );
}
