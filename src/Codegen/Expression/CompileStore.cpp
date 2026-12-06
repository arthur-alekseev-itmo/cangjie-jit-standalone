#include "CompileStore.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileStore::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& store = static_cast<const CHIR::Store&>(*instruction->instruction);
    const auto width = MemoryUtils::GetScalarMemoryWidth(context, *store.GetLocation());
    if (!width) {
        return;
    }
    const auto& source = context->global->types.Get(store.GetValue()->GetType());
    JIT_CHECKED(source.size && *source.size == (size_t{1} << static_cast<unsigned>(*width)));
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
