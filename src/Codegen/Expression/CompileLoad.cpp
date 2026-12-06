#include "CompileLoad.h"

#include "JitAssert.h"
#include "Machine/MemoryUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

void CompileLoad::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& load = static_cast<const CHIR::Load&>(*instruction->instruction);
    const auto width = MemoryUtils::GetScalarMemoryWidth(context, *load.GetLocation());
    if (!width) {
        return;
    }
    JIT_ASSERT(instruction->defs.size() == 1);
    auto& placement = context->placement;
    const auto result = context->numeration->GetBodyId(instruction->defs.front());
    MemoryUtils::Load(
        context,
        placement.GetLocation(load.GetLocation()),
        placement.GetLocation(result),
        *width,
        GPRegisterType::R11
    );
}
