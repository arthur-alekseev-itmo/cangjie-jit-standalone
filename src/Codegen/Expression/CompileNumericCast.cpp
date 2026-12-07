#include "CompileNumericCast.h"

#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/MemoryUtils.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

namespace {
using namespace asmjit::x86;
using Cangjie::OverflowStrategy;

void CompileIntegerCast(
    FunctionContext* context,
    const Location& source,
    const Location& result,
    const CHIR::Type* sourceType,
    const CHIR::Type* targetType,
    OverflowStrategy strategy
) {
    const auto sourceBits = TypeUtils::IntegerWidth(sourceType);
    const auto targetBits = TypeUtils::IntegerWidth(targetType);
    const auto sourceWidth = SystemVCallingConvention::GetOperandWidth(sourceBits);
    const auto targetWidth = SystemVCallingConvention::GetOperandWidth(targetBits);
    const bool sourceSigned = sourceType->IsSignedInteger();
    const bool targetSigned = targetType->IsSignedInteger();
    const bool checkLower = sourceSigned && (!targetSigned || sourceBits > targetBits);
    const auto sourceValueBits = sourceBits - sourceSigned;
    const auto targetValueBits = targetBits - targetSigned;
    const bool checkUpper = sourceValueBits > targetValueBits;
    const bool canOverflow = checkLower || checkUpper;
    const bool clamp = canOverflow && strategy == OverflowStrategy::SATURATING;
    if (canOverflow && strategy == OverflowStrategy::THROWING) {
        JIT_FAIL("throwing NumericCast requires exception support");
    }

    if (!clamp && (targetBits == sourceBits || (targetBits < sourceBits && source.AsGpRegister()))) {
        MemoryUtils::Move(context, source, result, targetWidth, GPRegisterType::R11);
        return;
    }

    const auto scratch =
        Location::GpRegister(static_cast<size_t>(GPRegisterType::R11), GPRegisterType::R11, OperandWidth::QWORD);
    auto& assembler = context->codegen.assembler;
    MemoryUtils::Move(context, source, scratch, sourceWidth, GPRegisterType::R11);
    if (clamp || targetBits > sourceBits) {
        TypeUtils::NormalizeInteger(assembler, r11, sourceBits, sourceSigned);
    }
    if (clamp && checkLower) {
        const uint64_t lower = targetSigned ? (UINT64_MAX << (targetBits - 1)) : 0;
        JIT_CHECKED(!assembler.mov(r10, lower));
        JIT_CHECKED(!assembler.cmp(r11, r10));
        JIT_CHECKED(!assembler.cmovl(r11, r10));
    }
    if (clamp && checkUpper) {
        // If this check is needed, targetValueBits is strictly less than 64.
        const uint64_t upper = (uint64_t{1} << targetValueBits) - 1;
        JIT_CHECKED(!assembler.mov(r10, upper));
        JIT_CHECKED(!assembler.cmp(r11, r10));
        if (sourceSigned) {
            JIT_CHECKED(!assembler.cmovg(r11, r10));
        } else {
            JIT_CHECKED(!assembler.cmova(r11, r10));
        }
    }
    MemoryUtils::Move(context, scratch, result, targetWidth, GPRegisterType::R11);
}

void CompileFloatCast(
    FunctionContext* context,
    const Location& from,
    const Location& to,
    const CHIR::Type* sourceType,
    const CHIR::Type* targetType
) {
    const auto sourceWidth = SystemVCallingConvention::GetOperandWidth(TypeUtils::TypeWidth(sourceType));
    const auto targetWidth = SystemVCallingConvention::GetOperandWidth(TypeUtils::TypeWidth(targetType));
    if (sourceWidth == targetWidth) {
        MemoryUtils::Move(context, from, to, targetWidth, GPRegisterType::R11);
        return;
    }
    const auto scratch = Location::SimdRegister(0, OperandWidth::QWORD);
    auto& assembler = context->codegen.assembler;
    MemoryUtils::Move(context, from, scratch, sourceWidth, GPRegisterType::R11);
    if (targetWidth == OperandWidth::QWORD) {
        JIT_CHECKED(!assembler.cvtss2sd(xmm0, xmm0));
    } else {
        JIT_CHECKED(!assembler.cvtsd2ss(xmm0, xmm0));
    }
    MemoryUtils::Move(context, scratch, to, targetWidth, GPRegisterType::R11);
}
}  // namespace

void CompileNumericCast::Compile(FunctionContext* context, LoweredInstruction* instruction) {
    const auto& cast = static_cast<const CHIR::NumericCast&>(*instruction->instruction);
    auto* source = cast.GetSourceValue();
    const auto* sourceType = source->GetType();
    const auto* targetType = cast.GetResult()->GetType();
    JIT_ASSERT(instruction->defs.size() == 1);
    const auto& from = context->placement.GetLocation(source);
    const auto& to = context->placement.GetLocation(context->numeration->GetBodyId(instruction->defs.front()));

    if (sourceType->IsInteger() && targetType->IsInteger()) {
        CompileIntegerCast(context, from, to, sourceType, targetType, cast.GetOverflowStrategy());
        return;
    }
    if (TypeUtils::IsFloating(sourceType) && TypeUtils::IsFloating(targetType)) {
        CompileFloatCast(context, from, to, sourceType, targetType);
        return;
    }
    JIT_FAIL("unsupported NumericCast type pair");
}
