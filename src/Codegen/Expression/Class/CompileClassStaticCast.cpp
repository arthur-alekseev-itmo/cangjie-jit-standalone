#include "CompileClassStaticCast.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void CopyEnumAsTuple(
    FunctionContext& context,
    const CHIR::ClassStaticCast& cast,
    const Location& source,
    const Location& result
) {
    auto& types = context.global->types;
    const auto& enumLayout = types.Get(cast.GetSourceType());
    const auto& tupleLayout = types.Get(cast.GetTargetType());
    JIT_ASSERT(enumLayout.size && tupleLayout.size && enumLayout.size == tupleLayout.size);
    JIT_ASSERT(enumLayout.referenceOffsets == tupleLayout.referenceOffsets);
    MemoryUtils::CopyStructField(&context, source, *enumLayout.size, 0, result, *tupleLayout.size, false);
}

} // namespace

void CompileClassStaticCast::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    const auto& cast = static_cast<const CHIR::ClassStaticCast&>(*instruction.instruction);
    const auto& source = context.placement.GetLocation(cast.GetSourceValue());
    const auto& result = context.placement.GetLocation(cast.GetResult());
    if (cast.GetSourceType()->IsEnum() && cast.GetTargetType()->IsTuple()) {
        CopyEnumAsTuple(context, cast, source, result);
        return;
    }
    JIT_ASSERT(cast.GetSourceType()->IsRef() && cast.GetTargetType()->IsRef());
    MemoryUtils::Move(&context, source, result, OperandWidth::QWORD, GPRegisterType::R11);
}
