#include "CompileStore.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void EmitScalarStore(FunctionContext* context, const CHIR::Value* value,
    const std::optional<SizedMemoryAddress>& access) {
    if (!access) {
        return;
    }
    const auto width = access->width;
    const auto& source = context->global->types.Get(value->GetType());
    JIT_ASSERT(source.size && *source.size == (size_t{1} << static_cast<unsigned>(width)));
    MemoryUtils::Store(context, context->placement.GetLocation(value), access->address, width,
        GPRegisterType::R11, GPRegisterType::R10);
}

} // namespace

void CompileStore::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    if (instruction->instruction->GetExprKind() == CHIR::ExprKind::STORE_ELEMENT_REF) {
        const auto& store = static_cast<const CHIR::StoreElementRef&>(*instruction->instruction);
        const auto access = MemoryUtils::ResolveScalarFieldAccess(context, *store.GetBase(), store.GetPath());
        EmitScalarStore(context, store.GetValue(), access);
        return;
    }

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
    EmitScalarStore(context, store.GetValue(), MemoryUtils::ResolveScalarAccess(context, *store.GetLocation()));
}
