#include "CompileStore.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileStore::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& store = static_cast<const CHIR::Store&>(*instruction->instruction);
    const auto* type = TypeUtils::StripRef(store.GetLocation()->GetType());
    if (type->IsStruct()) {
        auto* address = store.GetLocation();
        const auto& layout = context->global->types.Get(type);
        JIT_ASSERT(layout.size && store.GetValue()->GetType() == type && address->IsLocalVar() &&
                    static_cast<const CHIR::LocalVar*>(address)->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE);
        auto& placement = context->placement;
        MemoryUtils::CopyToAddress(
            context,
            placement.GetLocation(store.GetValue()),
            placement.GetLocation(address),
            *layout.size
        );
        return;
    }
    const auto width = MemoryUtils::GetScalarMemoryWidth(context, *store.GetLocation());
    if (!width) {
        return;
    }
    const auto& source = context->global->types.Get(store.GetValue()->GetType());
    JIT_ASSERT(source.size && *source.size == (size_t{1} << static_cast<unsigned>(*width)));
    auto& placement = context->placement;
    MemoryUtils::Store(
        context,
        placement.GetLocation(store.GetValue()),
        placement.GetLocation(store.GetLocation()),
        *width,
        GPRegisterType::R11,
        GPRegisterType::R10
    );
}
