#include "RuntimeCalls.h"

#include "Codegen/Function/SafepointRecorder.h"
#include "Codegen/Metadata/ExceptionEmission.h"
#include "Context/FunctionContext.h"

void RuntimeCalls::EmitTrackedCall(
    FunctionContext& context,
    Cangjie::CHIR::Expression& expression,
    void* target,
    const Cangjie::CHIR::Block* handler
) {
    const auto callOffset = EmitCall(context.codegen.assembler, target);
    ExceptionEmission::RecordCall(context, callOffset, handler);
    SafepointRecorder::Record(&context, &expression);
}
