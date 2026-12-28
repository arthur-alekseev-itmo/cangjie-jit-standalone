#include "CompileBinop.h"

#include "JitAssert.h"
#include "Machine/CallingConvention.h"
#include "Machine/CpuFeatures.h"
#include "Machine/MemoryUtils.h"
#include "Runtime/NativePackageLoader.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

#include <functional>

namespace {
using namespace asmjit::x86;
using Kind = CHIR::BinaryExprKind;
using Cangjie::OverflowStrategy;

constexpr auto LEFT = GPRegisterType::R10;
constexpr auto RIGHT = GPRegisterType::R11;

Location Scratch(GPRegisterType reg, OperandWidth width) {
    return Location::GpRegister(static_cast<size_t>(reg), reg, width);
}

Gp AtWidth(const Gp& reg, OperandWidth width) {
    switch (width) {
        case OperandWidth::BYTE:
            return reg.r8();
        case OperandWidth::WORD:
            return reg.r16();
        case OperandWidth::DWORD:
            return reg.r32();
        case OperandWidth::QWORD:
            return reg.r64();
        default:
            JIT_FAIL("invalid binary operand width");
    }
}

void EmitComparison(Assembler& a, Kind op, bool isSigned) {
    switch (op) {
        case Kind::EQUAL:
            JIT_CHECKED(!a.sete(r10b));
            return;
        case Kind::NOTEQUAL:
            JIT_CHECKED(!a.setne(r10b));
            return;
        case Kind::LT:
            JIT_CHECKED(!(isSigned ? a.setl(r10b) : a.setb(r10b)));
            return;
        case Kind::LE:
            JIT_CHECKED(!(isSigned ? a.setle(r10b) : a.setbe(r10b)));
            return;
        case Kind::GT:
            JIT_CHECKED(!(isSigned ? a.setg(r10b) : a.seta(r10b)));
            return;
        case Kind::GE:
            JIT_CHECKED(!(isSigned ? a.setge(r10b) : a.setae(r10b)));
            return;
        default:
            JIT_FAIL("unsupported binary comparison");
    }
}

bool IsShift(Kind op) { return op == Kind::LSHIFT || op == Kind::RSHIFT; }

void CompileIntegerDivRem(
    FunctionContext* context,
    const CHIR::BinaryExpressionBase& expr,
    const Location& result,
    OperandWidth width,
    size_t bits,
    bool isSigned
) {
    constexpr auto quotient = GPRegisterType::RAX;
    constexpr auto remainder = GPRegisterType::RDX;
    const bool isRemainder = expr.GetOpKind() == Kind::MOD;
    const auto strategy = expr.GetOverflowStrategy();
    const bool saturates = strategy == OverflowStrategy::SATURATING || strategy == OverflowStrategy::NA;
    auto& a = context->codegen.assembler;
    MemoryUtils::Move(
        context,
        context->placement.GetLocation(expr.GetLHSOperand()),
        Scratch(quotient, width),
        width,
        RIGHT
    );
    MemoryUtils::Move(
        context,
        context->placement.GetLocation(expr.GetRHSOperand()),
        Scratch(RIGHT, width),
        width,
        LEFT
    );
    TypeUtils::NormalizeInteger(a, rax, bits, isSigned);
    TypeUtils::NormalizeInteger(a, r11, bits, isSigned);

    asmjit::Label done;
    // Narrow operands divide in 64 bits, so only saturating quotients need a narrow overflow check.
    if (isSigned && (bits == 64 || (!isRemainder && saturates))) {
        done = a.newLabel();
        const auto divide = a.newLabel();
        const uint64_t minimum = UINT64_MAX << (bits - 1);
        JIT_CHECKED(!a.cmp(r11, -1));
        JIT_CHECKED(!a.jne(divide));
        JIT_CHECKED(!a.mov(rdx, minimum));
        JIT_CHECKED(!a.cmp(rax, rdx));
        JIT_CHECKED(!a.jne(divide));
        if (isRemainder) {
            JIT_CHECKED(!a.xor_(edx, edx));
        } else if (saturates) {
            JIT_CHECKED(!a.mov(rax, (uint64_t{1} << (bits - 1)) - 1));
        }
        JIT_CHECKED(!a.jmp(done));
        JIT_CHECKED(!a.bind(divide));
    }

    // Zero divisors are undefined until language exceptions can be emitted.
    if (isSigned) {
        JIT_CHECKED(!a.cqo());
        JIT_CHECKED(!a.idiv(r11));
    } else {
        JIT_CHECKED(!a.xor_(edx, edx));
        JIT_CHECKED(!a.div(r11));
    }
    if (done.isValid()) {
        JIT_CHECKED(!a.bind(done));
    }
    MemoryUtils::Move(context, Scratch(isRemainder ? remainder : quotient, width), result, width, RIGHT);
}

void CompileShift(
    FunctionContext* context,
    const CHIR::BinaryExpressionBase& expr,
    const Location& result,
    OperandWidth width,
    bool isSigned
) {
    constexpr auto count = GPRegisterType::RCX;
    const auto rhsWidth =
        SystemVCallingConvention::GetOperandWidth(TypeUtils::IntegerWidth(expr.GetRHSOperand()->GetType()));
    MemoryUtils::Move(
        context,
        context->placement.GetLocation(expr.GetLHSOperand()),
        Scratch(LEFT, width),
        width,
        count
    );
    // Read the RHS at its own width to preserve the frame-slot displacement. Invalid counts are undefined.
    MemoryUtils::Move(
        context,
        context->placement.GetLocation(expr.GetRHSOperand()),
        Scratch(count, rhsWidth),
        rhsWidth,
        LEFT
    );
    auto& a = context->codegen.assembler;
    const auto value = AtWidth(r10, width);
    if (expr.GetOpKind() == Kind::LSHIFT) {
        JIT_CHECKED(!a.shl(value, cl));
    } else if (isSigned) {
        JIT_CHECKED(!a.sar(value, cl));
    } else {
        JIT_CHECKED(!a.shr(value, cl));
    }
    MemoryUtils::Move(context, Scratch(LEFT, width), result, width, count);
}

void CompileIntegerBinop(FunctionContext* context, const CHIR::BinaryExpressionBase& expr, const Location& result) {
    auto* lhs = expr.GetLHSOperand();
    auto* rhs = expr.GetRHSOperand();
    const auto* type = lhs->GetType();
    const auto op = expr.GetOpKind();
    const bool comparison = expr.IsComparisonOperator();
    if (type->IsBoolean() && op != Kind::EQUAL && op != Kind::NOTEQUAL) {
        JIT_FAIL("unsupported Boolean binary operator");
    }
    if (op == Kind::ADD || op == Kind::SUB || op == Kind::MUL) {
        const auto strategy = expr.GetOverflowStrategy();
        // Until exception emission is supported, overflow in throwing mode is undefined.
        if (strategy != OverflowStrategy::NA && strategy != OverflowStrategy::WRAPPING &&
            strategy != OverflowStrategy::THROWING) {
            JIT_FAIL("unsupported integer binary overflow strategy");
        }
    }

    const auto bits = TypeUtils::TypeWidth(type);
    const auto width = SystemVCallingConvention::GetOperandWidth(bits);
    const bool isSigned = type->IsSignedInteger();
    if (op == Kind::DIV || op == Kind::MOD) {
        CompileIntegerDivRem(context, expr, result, width, bits, isSigned);
        return;
    }
    if (IsShift(op)) {
        CompileShift(context, expr, result, width, isSigned);
        return;
    }
    auto& a = context->codegen.assembler;
    MemoryUtils::Move(context, context->placement.GetLocation(lhs), Scratch(LEFT, width), width, RIGHT);
    MemoryUtils::Move(context, context->placement.GetLocation(rhs), Scratch(RIGHT, width), width, LEFT);
    const auto left = AtWidth(r10, width);
    const auto right = AtWidth(r11, width);
    if (comparison) {
        JIT_CHECKED(!a.cmp(left, right));
        EmitComparison(a, op, isSigned);
        MemoryUtils::Move(context, Scratch(LEFT, OperandWidth::BYTE), result, OperandWidth::BYTE, RIGHT);
        return;
    }
    switch (op) {
        case Kind::ADD:
            JIT_CHECKED(!a.add(left, right));
            break;
        case Kind::SUB:
            JIT_CHECKED(!a.sub(left, right));
            break;
        case Kind::MUL:
            // No two-operand byte IMUL; only the low byte of the product is used.
            JIT_CHECKED(!(width == OperandWidth::BYTE ? a.imul(r10d, r11d) : a.imul(left, right)));
            break;
        case Kind::BITAND:
            JIT_CHECKED(!a.and_(left, right));
            break;
        case Kind::BITOR:
            JIT_CHECKED(!a.or_(left, right));
            break;
        case Kind::BITXOR:
            JIT_CHECKED(!a.xor_(left, right));
            break;
        default:
            JIT_FAIL("unsupported integer binary operator");
    }
    MemoryUtils::Move(context, Scratch(LEFT, width), result, width, RIGHT);
}

void CompileExp(FunctionContext* context, const CHIR::BinaryExpressionBase& expr, const Location& result) {
    using Type = CHIR::Type;
    constexpr auto width = OperandWidth::QWORD;
    auto* lhs = expr.GetLHSOperand();
    auto* rhs = expr.GetRHSOperand();
    const auto lhsKind = lhs->GetType()->GetTypeKind();
    const auto rhsKind = rhs->GetType()->GetTypeKind();
    JIT_ASSERT(lhsKind == expr.GetResult()->GetType()->GetTypeKind());
    auto& a = context->codegen.assembler;
    if (lhsKind == Type::TYPE_FLOAT64) {
        JIT_ASSERT(rhsKind == Type::TYPE_FLOAT64 || rhsKind == Type::TYPE_INT64);
        const bool realExponent = rhsKind == Type::TYPE_FLOAT64;
        const auto target = context->global->runtime.GetPackageLoader().Resolve("std.core",
            realExponent ? "CJ_CORE_CPow" : "CJ_CORE_FastPowerDoubleInt64");
        const auto base = Location::SimdRegister(0, width);
        const auto stagedExponent = Scratch(RIGHT, width);
        MemoryUtils::Move(context, context->placement.GetLocation(rhs), stagedExponent, width, LEFT);
        MemoryUtils::Move(context, context->placement.GetLocation(lhs), base, width, LEFT);
        const auto exponent = realExponent ? Location::SimdRegister(1, width) : Scratch(GPRegisterType::RDI, width);
        MemoryUtils::Move(context, stagedExponent, exponent, width, LEFT);
        JIT_CHECKED(!a.mov(r11, reinterpret_cast<uintptr_t>(target)));
        JIT_CHECKED(!a.call(r11));
        MemoryUtils::Move(context, base, result, width, RIGHT);
        return;
    }

    JIT_ASSERT(lhsKind == Type::TYPE_INT64 && rhsKind == Type::TYPE_UINT64);
    MemoryUtils::Move(context, context->placement.GetLocation(lhs), Scratch(LEFT, width), width, RIGHT);
    MemoryUtils::Move(context, context->placement.GetLocation(rhs), Scratch(RIGHT, width), width, LEFT);
    const bool saturates = expr.GetOverflowStrategy() == OverflowStrategy::SATURATING;
    const auto done = a.newLabel();
    asmjit::Label overflow;
    if (saturates) {
        overflow = a.newLabel();
        const auto haveLimit = a.newLabel();
        JIT_CHECKED(!a.mov(rdx, INT64_MAX));
        JIT_CHECKED(!a.test(r10, r10));
        JIT_CHECKED(!a.jns(haveLimit));
        JIT_CHECKED(!a.test(r11b, 1));
        JIT_CHECKED(!a.jz(haveLimit));
        JIT_CHECKED(!a.not_(rdx)); // Negative base and odd exponent saturate to INT64_MIN.
        JIT_CHECKED(!a.bind(haveLimit));
    }
    // Exponentiation by squaring. Do not square once no exponent bits remain.
    // As with other integer operators, throwing overflow requires language exception support.
    const auto loop = a.newLabel();
    const auto next = a.newLabel();
    JIT_CHECKED(!a.mov(eax, 1));
    JIT_CHECKED(!a.test(r11, r11));
    JIT_CHECKED(!a.jz(done));
    JIT_CHECKED(!a.bind(loop));
    JIT_CHECKED(!a.test(r11b, 1));
    JIT_CHECKED(!a.jz(next));
    JIT_CHECKED(!a.imul(rax, r10));
    if (saturates) {
        JIT_CHECKED(!a.jo(overflow));
    }
    JIT_CHECKED(!a.bind(next));
    JIT_CHECKED(!a.shr(r11, 1));
    JIT_CHECKED(!a.jz(done));
    JIT_CHECKED(!a.imul(r10, r10));
    if (saturates) {
        JIT_CHECKED(!a.jo(overflow));
    }
    JIT_CHECKED(!a.jmp(loop));
    if (saturates) {
        JIT_CHECKED(!a.bind(overflow));
        JIT_CHECKED(!a.mov(rax, rdx));
    }
    JIT_CHECKED(!a.bind(done));
    MemoryUtils::Move(context, Scratch(GPRegisterType::RAX, width), result, width, RIGHT);
}

template<typename Operation>
auto ApplyFloat16(_Float16 lhs, _Float16 rhs) {
    return Operation{}(lhs, rhs);
}

asmjit::Imm Float16Helper(Kind op) {
    switch (op) {
        case Kind::ADD: return &ApplyFloat16<std::plus<>>;
        case Kind::SUB: return &ApplyFloat16<std::minus<>>;
        case Kind::MUL: return &ApplyFloat16<std::multiplies<>>;
        case Kind::DIV: return &ApplyFloat16<std::divides<>>;
        case Kind::EQUAL: return &ApplyFloat16<std::equal_to<>>;
        case Kind::NOTEQUAL: return &ApplyFloat16<std::not_equal_to<>>;
        case Kind::LT: return &ApplyFloat16<std::less<>>;
        case Kind::LE: return &ApplyFloat16<std::less_equal<>>;
        case Kind::GT: return &ApplyFloat16<std::greater<>>;
        case Kind::GE: return &ApplyFloat16<std::greater_equal<>>;
        default: JIT_FAIL("unsupported Float16 binary operator");
    }
}

// Unordered sets ZF, PF and CF. Only != should be true for NaN.
void EmitFloatComparison(Assembler& a, Kind op, OperandWidth width) {
    JIT_CHECKED(!(width == OperandWidth::QWORD ? a.ucomisd(xmm0, xmm1) : a.ucomiss(xmm0, xmm1)));
    EmitComparison(a, op, false);
    if (op == Kind::NOTEQUAL) {
        JIT_CHECKED(!a.setp(r11b));
        JIT_CHECKED(!a.or_(r10b, r11b));
    } else if (op == Kind::EQUAL || op == Kind::LT || op == Kind::LE) {
        JIT_CHECKED(!a.setnp(r11b));
        JIT_CHECKED(!a.and_(r10b, r11b));
    }
}

void EmitFloatArithmetic(Assembler& a, Kind op, OperandWidth width) {
    const bool single = width != OperandWidth::QWORD;
    switch (op) {
        case Kind::ADD:
            JIT_CHECKED(!(single ? a.addss(xmm0, xmm1) : a.addsd(xmm0, xmm1)));
            break;
        case Kind::SUB:
            JIT_CHECKED(!(single ? a.subss(xmm0, xmm1) : a.subsd(xmm0, xmm1)));
            break;
        case Kind::MUL:
            JIT_CHECKED(!(single ? a.mulss(xmm0, xmm1) : a.mulsd(xmm0, xmm1)));
            break;
        case Kind::DIV:
            JIT_CHECKED(!(single ? a.divss(xmm0, xmm1) : a.divsd(xmm0, xmm1)));
            break;
        default:
            JIT_FAIL("unsupported floating-point binary operator");
    }
}

// PINSRW preserves the other lanes. Clear them before packed conversion so
// unrelated bit patterns cannot trigger floating-point exceptions.
void LoadFloatOperands(FunctionContext* context, const CHIR::BinaryExpressionBase& expr, OperandWidth width) {
    auto& a = context->codegen.assembler;
    if (width == OperandWidth::WORD) {
        JIT_CHECKED(!a.pxor(xmm0, xmm0));
        JIT_CHECKED(!a.pxor(xmm1, xmm1));
    }
    const auto& lhs = context->placement.GetLocation(expr.GetLHSOperand());
    const auto& rhs = context->placement.GetLocation(expr.GetRHSOperand());
    MemoryUtils::Move(context, lhs, Location::SimdRegister(0, width), width, RIGHT);
    MemoryUtils::Move(context, rhs, Location::SimdRegister(1, width), width, RIGHT);
}

void EmitFloatBinop(Assembler& a, const CHIR::BinaryExpressionBase& expr, OperandWidth width) {
    if (width == OperandWidth::WORD) {
        JIT_CHECKED(!a.vcvtph2ps(xmm0, xmm0));
        JIT_CHECKED(!a.vcvtph2ps(xmm1, xmm1));
    }
    if (expr.IsComparisonOperator()) {
        EmitFloatComparison(a, expr.GetOpKind(), width);
        return;
    }
    EmitFloatArithmetic(a, expr.GetOpKind(), width);
    if (width == OperandWidth::WORD) {
        JIT_CHECKED(!a.vcvtps2ph(xmm0, xmm0, 0));
    }
}

void CompileFloatBinop(FunctionContext* context, const CHIR::BinaryExpressionBase& expr, const Location& result) {
    const auto bits = TypeUtils::TypeWidth(expr.GetLHSOperand()->GetType());
    const auto width = SystemVCallingConvention::GetOperandWidth(bits);
    LoadFloatOperands(context, expr, width);
    auto& a = context->codegen.assembler;
    const bool useHelper = width == OperandWidth::WORD && !HasF16C();
    if (useHelper) {
        JIT_CHECKED(!a.mov(r11, Float16Helper(expr.GetOpKind())));
        JIT_CHECKED(!a.call(r11));
    } else {
        EmitFloatBinop(a, expr, width);
    }
    if (expr.IsComparisonOperator()) {
        const auto reg = useHelper ? GPRegisterType::RAX : LEFT;
        MemoryUtils::Move(context, Scratch(reg, OperandWidth::BYTE), result, OperandWidth::BYTE, RIGHT);
        return;
    }
    MemoryUtils::Move(context, Location::SimdRegister(0, width), result, width, RIGHT);
}
}  // namespace

void CompileBinop::Compile(FunctionContext* context, const LoweredInstruction& instruction) {
    const auto& expr = static_cast<const CHIR::BinaryExpressionBase&>(*instruction.instruction);
    const auto* type = expr.GetLHSOperand()->GetType();
    const auto* resultType = expr.GetResult()->GetType();
    const auto& result = context->placement.GetLocation(context->numeration->GetBodyId(instruction.defs.front()));
    if (expr.GetOpKind() == Kind::EXP) {
        CompileExp(context, expr, result);
        return;
    }
    const auto* rhsType = expr.GetRHSOperand()->GetType();
    const bool validOperands = IsShift(expr.GetOpKind()) ? type->IsInteger() && rhsType->IsInteger()
                                                         : type->GetTypeKind() == rhsType->GetTypeKind();
    if (!validOperands ||
        (expr.IsComparisonOperator() ? !resultType->IsBoolean() : resultType->GetTypeKind() != type->GetTypeKind())) {
        JIT_FAIL("unsupported binary operand or result types");
    }
    if (type->IsInteger() || type->IsBoolean()) {
        CompileIntegerBinop(context, expr, result);
        return;
    }
    if (TypeUtils::IsFloatingRepresentation(type)) {
        CompileFloatBinop(context, expr, result);
        return;
    }
    JIT_FAIL("unsupported binary operand type");
}
