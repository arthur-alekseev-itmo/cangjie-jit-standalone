#include "CompileClassStaticCast.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileClassStaticCast::Compile(FunctionContext& context, const LoweredInstruction& instruction) {
    const auto& cast = static_cast<const CHIR::ClassStaticCast&>(*instruction.instruction);
    JIT_ASSERT(cast.GetSourceType()->IsRef() && cast.GetTargetType()->IsRef());
    const auto& source = context.placement.GetLocation(cast.GetSourceValue());
    const auto& result = context.placement.GetLocation(cast.GetResult());
    MemoryUtils::Move(&context, source, result, OperandWidth::QWORD, GPRegisterType::R11);
}
