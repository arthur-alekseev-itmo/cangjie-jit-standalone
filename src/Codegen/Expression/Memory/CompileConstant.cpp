#include "CompileConstant.h"

#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {

void CompileStringLiteral(FunctionContext& context, const CHIR::Constant& constant, const Location& to) {
    const auto* type = constant.GetResult()->GetType();
    JIT_ASSERT(type->IsStruct());
    if (type->IsLocalRegion(context.global->types.GetBuilder())) {
        JIT_FAIL("local-region string literals are not supported");
    }

    const auto bytes = constant.GetStringLitVal();
    const auto backing = context.global->runtime.GetStringLiteralBacking(bytes);
    const auto& layout = context.global->types.Get(type);
    JIT_ASSERT(layout.size && layout.fields.size() == 3);
    JIT_ASSERT(layout.fields[0].name == "myData");
    JIT_ASSERT(layout.fields[1].name == "start");
    JIT_ASSERT(layout.fields[2].name == "length");
    const auto slot = MemoryUtils::FrameDisplacement(to, *layout.size);
    const auto dataOffset = slot + static_cast<int32_t>(layout.fields[0].offset);
    const auto startOffset = slot + static_cast<int32_t>(layout.fields[1].offset);
    const auto lengthOffset = slot + static_cast<int32_t>(layout.fields[2].offset);

    namespace x86 = asmjit::x86;
    auto& assembler = context.codegen.assembler;
    assembler.mov(x86::r11, backing);
    assembler.mov(x86::qword_ptr(x86::rbp, dataOffset), x86::r11);
    assembler.mov(x86::dword_ptr(x86::rbp, startOffset), 0);
    assembler.mov(x86::dword_ptr(x86::rbp, lengthOffset), static_cast<uint32_t>(bytes.size()));
}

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
        JIT_ASSERT(instruction->defs.size() == 1);
        const auto result = context->numeration->GetBodyId(instruction->defs.front());
        CompileStringLiteral(*context, constant, context->placement.GetLocation(result));
        return;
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
