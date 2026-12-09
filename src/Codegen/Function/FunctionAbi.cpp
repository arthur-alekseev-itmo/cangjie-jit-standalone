#include "CompileFunction.h"

#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

constexpr auto MOVE_SCRATCH = GPRegisterType::R11;

void CompileFunction::EmitArgumentStore(FunctionContext* context) {
    const auto& params = context->signature.params;
    for (size_t i = 0; i < params.size(); ++i) {
        const auto id = context->numeration->GetParamId(i);
        const auto width = SystemVCallingConvention::GetOperandWidth(params[i].abiType.bitWidth);
        MemoryUtils::Move(
            context,
            context->argumentLocations.parameterLocations[i],
            context->placement.GetLocation(id),
            width,
            MOVE_SCRATCH
        );
    }
}

void CompileFunction::EmitReturnStore(FunctionContext* context) {
    const auto& destination = context->argumentLocations.returnLocation;
    if (!destination) {
        return;
    }
    auto* result = context->function->GetReturnValue();
    const auto width = SystemVCallingConvention::GetOperandWidth(context->signature.directReturnType->bitWidth);
    if (result->GetExpr()->GetExprKind() == CHIR::ExprKind::ALLOCATE) {
        const MemoryAddress address{context->placement.GetLocation(result)};
        MemoryUtils::Load(context, address, *destination, width, MOVE_SCRATCH);
        return;
    }
    MemoryUtils::Move(context, context->placement.GetLocation(result), *destination, width, MOVE_SCRATCH);
}
