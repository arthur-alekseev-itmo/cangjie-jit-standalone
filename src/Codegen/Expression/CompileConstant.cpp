#include "CompileConstant.h"

#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {
uint64_t LiteralBits(const CHIR::Constant& constant, size_t width) {
    if (constant.IsNullLit()) {
        return 0;
    }
    if (constant.IsBoolLit()) {
        return constant.GetBoolLitVal();
    }
    if (constant.IsRuneLit()) {
        return constant.GetRuneLitVal();
    }
    if (constant.IsSignedIntLit()) {
        return static_cast<uint64_t>(constant.GetSignedIntLitVal());
    }
    if (constant.IsUnSignedIntLit()) {
        return constant.GetUnsignedIntLitVal();
    }
    if (constant.IsFloatLit()) {
        const auto value = constant.GetFloatLitVal();
        switch (width) {
            case 16: return __builtin_bit_cast(uint16_t, static_cast<_Float16>(value));
            case 32: return __builtin_bit_cast(uint32_t, static_cast<float>(value));
            case 64: return __builtin_bit_cast(uint64_t, value);
        }
    }
    JIT_FAIL("unsupported CHIR constant literal");
}
} // namespace

void CompileConstant::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& constant = static_cast<const CHIR::Constant&>(*instruction->instruction);
    if (constant.IsStringLit()) {
        JIT_FAIL("managed string literals are not supported");
    }
    const auto* type = constant.GetResult()->GetType();
    if (type->IsUnit() || type->IsNothing()) {
        return;
    }
    const auto width = TypeUtils::TypeWidth(type);
    if (width == 0) {
        JIT_FAIL("unsupported CHIR constant result type");
    }
    JIT_CHECKED(instruction->defs.size() == 1);
    const auto result = context->numeration->GetBodyId(instruction->defs.front());
    MemoryUtils::MoveImmediate(
        context,
        LiteralBits(constant, width),
        context->placement.GetLocation(result),
        SystemVCallingConvention::GetOperandWidth(width),
        GPRegisterType::R11
    );
}
