#include "CompileTuple.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileTuple::Compile(FunctionContext* context, const LoweredInstruction& instruction) {
    const auto& tuple = static_cast<const CHIR::Tuple&>(*instruction.instruction);
    const auto* result = tuple.GetResult();
    const auto& layout = context->global->types.Get(result->GetType());
    const auto elements = tuple.GetElementValues();
    const auto& destination = context->placement.GetLocation(result);
    JIT_CHECKED(layout.size);
    JIT_ASSERT(elements.size() == layout.fields.size() ||
        (result->GetType()->IsEnum() && elements.size() == 1 && layout.fields.size() == 2));
    const auto frameIndex = destination.AsStack()->index;
    for (size_t i = 0; i < elements.size(); ++i) {
        const auto& field = layout.fields[i];
        const auto& fieldLayout = context->global->types.Get(field.type);
        JIT_CHECKED(fieldLayout.size && fieldLayout.fields.empty());
        const auto size = *fieldLayout.size;
        if (size == 0) {
            continue;
        }
        const auto fieldIndex = frameIndex + *layout.size - field.offset - size;
        const auto width = SystemVCallingConvention::GetOperandWidth(size * 8);
        MemoryUtils::Move(
            context, context->placement.GetLocation(elements[i]), Location::Stack(fieldIndex), width, GPRegisterType::R11
        );
    }
    if (elements.size() != layout.fields.size()) {
        const auto payloadOffset = layout.fields.back().offset;
        const auto displacement = MemoryUtils::FrameDisplacement(destination, *layout.size, payloadOffset);
        context->codegen.assembler.mov(asmjit::x86::qword_ptr(asmjit::x86::rbp, displacement), 0);
    }
}
