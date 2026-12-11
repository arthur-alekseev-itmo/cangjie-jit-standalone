#include "CompileField.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {
struct FieldOperand {
    CHIR::Value* base;
    FieldLayout field;
};

FieldOperand ResolveField(TypeRegistry& types, const CHIR::Expression& expression) {
    if (expression.GetExprKind() == CHIR::ExprKind::FIELD) {
        const auto& field = static_cast<const CHIR::Field&>(expression);
        auto* base = field.GetBase();
        const auto* type = base->GetType();
        JIT_ASSERT(base->IsLocalVar() || base->IsParameter());
        JIT_ASSERT(type->IsStruct() || type->IsTuple() || type->IsEnum());
        return {base, types.ResolveField(base->GetType(), field.GetPath())};
    }
    const auto& field = static_cast<const CHIR::FieldByName&>(expression);
    auto* base = field.GetBase();
    JIT_ASSERT((base->IsLocalVar() || base->IsParameter()) && base->GetType()->IsStruct());
    return {base, types.ResolveField(base->GetType(), field.GetNames())};
}
}  // namespace

void CompileField::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    auto& types = context->global->types;
    const auto [base, field] = ResolveField(types, *instruction->instruction);
    const auto& object_layout = types.Get(base->GetType());
    const auto& field_layout = types.Get(field.type);
    JIT_ASSERT(object_layout.size && field_layout.size && instruction->defs.size() == 1);
    auto& placement = context->placement;
    const auto result = context->numeration->GetBodyId(instruction->defs.front());
    MemoryUtils::CopyStructField(
        context,
        placement.GetLocation(base),
        *object_layout.size,
        field.offset,
        placement.GetLocation(result),
        *field_layout.size,
        base->IsParameter()
    );
}
