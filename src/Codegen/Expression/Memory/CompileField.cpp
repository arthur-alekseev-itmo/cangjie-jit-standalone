#include "CompileField.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileField::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    auto& types = context->global->types;
    const auto& expression = static_cast<const CHIR::Field&>(*instruction->instruction);
    const auto* base = expression.GetBase();
    const auto* type = base->GetType();
    JIT_ASSERT(base->IsLocalVar() || base->IsParameter());
    JIT_ASSERT(type->IsStruct() || type->IsTuple() || type->IsEnum());
    const auto field = types.ResolveField(type, expression.GetPath());
    const auto& object_layout = types.Get(type);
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
