#include "CompileStore.h"

#include "Codegen/RuntimeCalls.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void EmitStore(
    FunctionContext* context,
    CHIR::Expression& expression,
    const CHIR::Value* value,
    const std::optional<MemoryAccess>& access
) {
    if (!access) {
        return;
    }
    const auto& [to, width] = access->memory;
    const auto& source = context->global->types.Get(value->GetType());
    JIT_ASSERT(source.size && *source.size == (size_t{1} << static_cast<unsigned>(width)));
    const auto& from = context->placement.GetLocation(value);
    if (access->isManaged) {
        RuntimeCalls::EmitWriteRefField(*context, expression, from, to);
        return;
    }
    MemoryUtils::Store(context, from, to, width, GPRegisterType::R11, GPRegisterType::R10);
}

void EmitAggregateStore(FunctionContext* context, const CHIR::Store& store, const CHIR::Type* type) {
    const auto* from = store.GetValue();
    const auto* to = store.GetLocation();
    const auto& layout = context->global->types.Get(type);
    const bool isValue = from->IsParameter() || from->IsLocalVar();
    const bool isAllocation = to->IsLocalVar() &&
        static_cast<const CHIR::LocalVar*>(to)->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE;
    JIT_ASSERT(layout.size && from->GetType() == type && isValue && isAllocation);
    auto& placement = context->placement;
    MemoryUtils::CopyToAddress(
        context,
        placement.GetLocation(from),
        placement.GetLocation(to),
        *layout.size,
        from->IsParameter()
    );
}

} // namespace

void CompileStore::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    if (instruction->instruction->GetExprKind() == CHIR::ExprKind::STORE_ELEMENT_REF) {
        auto& store = static_cast<CHIR::StoreElementRef&>(*instruction->instruction);
        const auto access = MemoryUtils::ResolveFieldAccess(context, *store.GetBase(), store.GetPath());
        EmitStore(context, store, store.GetValue(), access);
        return;
    }

    auto& store = static_cast<CHIR::Store&>(*instruction->instruction);
    const auto* type = TypeUtils::StripRef(store.GetLocation()->GetType());
    if (type->IsStruct() || type->IsEnum()) {
        EmitAggregateStore(context, store, type);
        return;
    }
    EmitStore(context, store, store.GetValue(), MemoryUtils::ResolveAccess(context, *store.GetLocation()));
}
