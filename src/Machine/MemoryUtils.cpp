#include "MemoryUtils.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"

#include <limits>

namespace {
using namespace asmjit;
namespace x86 = asmjit::x86;

x86::Gp GpOperand(GPRegisterType reg, OperandWidth width) {
    constexpr uint32_t ids[] = {
        x86::Gp::kIdAx, x86::Gp::kIdBx, x86::Gp::kIdCx, x86::Gp::kIdDx,
        x86::Gp::kIdSi, x86::Gp::kIdDi, x86::Gp::kIdBp, x86::Gp::kIdSp,
        x86::Gp::kIdR8, x86::Gp::kIdR9, x86::Gp::kIdR10, x86::Gp::kIdR11,
        x86::Gp::kIdR12, x86::Gp::kIdR13, x86::Gp::kIdR14, x86::Gp::kIdR15,
    };
    const auto index = static_cast<unsigned>(reg);
    JIT_CHECKED(index < static_cast<unsigned>(GPRegisterType::COUNT));
    const auto id = ids[index];
    switch (width) {
        case OperandWidth::BYTE: return x86::gpb_lo(id);
        case OperandWidth::WORD: return x86::gpw(id);
        case OperandWidth::DWORD: return x86::gpd(id);
        default: return x86::gpq(id);
    }
}

Operand ToOperand(const Location& location, OperandWidth width, uint32_t bytes) {
    constexpr auto maxDisplacement = static_cast<size_t>(std::numeric_limits<int32_t>::max());
    constexpr size_t incomingBase = 2 * sizeof(uint64_t); // saved RBP and return address
    if (const auto* reg = location.AsGpRegister()) {
        return GpOperand(reg->type, width);
    }
    if (const auto* reg = location.AsSimdRegister()) {
        JIT_CHECKED(reg->index < 16);
        return x86::xmm(static_cast<uint32_t>(reg->index));
    }
    if (const auto* stack = location.AsStack()) {
        if (stack->base == Location::StackBase::Rsp) {
            JIT_CHECKED(stack->index <= maxDisplacement);
            return x86::ptr(x86::rsp, static_cast<int32_t>(stack->index), bytes);
        }
        JIT_CHECKED(stack->index <= maxDisplacement - bytes);
        return x86::ptr(x86::rbp, -static_cast<int32_t>(stack->index + bytes), bytes);
    }
    const auto* incoming = location.AsIncomingStack();
    JIT_CHECKED(incoming->index <= (maxDisplacement - incomingBase) / sizeof(uint64_t));
    const auto displacement = incomingBase + incoming->index * sizeof(uint64_t);
    return x86::ptr(x86::rbp, static_cast<int32_t>(displacement), bytes);
}
} // namespace

void MemoryUtils::Move(
    FunctionContext* context,
    const Location& from,
    const Location& to,
    OperandWidth width,
    GPRegisterType workbench
) {
    auto& assembler = context->codegen.assembler;
    const auto emit = [&assembler](auto instruction, const auto&... operands) {
        JIT_CHECKED(!assembler.emit(instruction, operands...));
    };

    JIT_CHECKED(width < OperandWidth::COUNT);
    const bool fromXmm = from.AsSimdRegister() != nullptr;
    const bool toXmm = to.AsSimdRegister() != nullptr;
    const auto* fromGp = from.AsGpRegister();
    const auto* toGp = to.AsGpRegister();
    const auto bytes = 1u << static_cast<unsigned>(width);
    const auto src = ToOperand(from, width, bytes);
    const auto dst = ToOperand(to, width, bytes);

    if (!fromXmm && !toXmm && (fromGp || toGp)) {
        emit(x86::Inst::kIdMov, dst, src);
        return;
    }
    if (src.isMem() && dst.isMem()) {
        const auto scratch = GpOperand(workbench, width);
        emit(x86::Inst::kIdMov, scratch, src);
        emit(x86::Inst::kIdMov, dst, scratch);
        return;
    }
    if (width == OperandWidth::WORD && toXmm && !fromXmm) {
        const Operand input = fromGp ? GpOperand(fromGp->type, OperandWidth::DWORD) : src;
        emit(x86::Inst::kIdPinsrw, dst, input, 0);
        return;
    }
    if (width == OperandWidth::WORD && fromXmm && toGp) {
        emit(x86::Inst::kIdPextrw, GpOperand(toGp->type, OperandWidth::DWORD), src, 0);
        return;
    }
    if (width == OperandWidth::WORD && fromXmm && toXmm) {
        const auto scratch = GpOperand(workbench, OperandWidth::DWORD);
        emit(x86::Inst::kIdPextrw, scratch, src, 0);
        emit(x86::Inst::kIdPinsrw, dst, scratch, 0);
        return;
    }
    if (width == OperandWidth::WORD && fromXmm && dst.isMem()) {
        const auto scratch = GpOperand(workbench, OperandWidth::DWORD);
        emit(x86::Inst::kIdPextrw, scratch, src, 0);
        emit(x86::Inst::kIdMov, dst, scratch.r16());
        return;
    }
    if ((fromXmm || toXmm) && (width == OperandWidth::DWORD || width == OperandWidth::QWORD)) {
        const bool hasGp = fromGp || toGp;
        const auto instruction = width == OperandWidth::DWORD
            ? (hasGp ? x86::Inst::kIdMovd : x86::Inst::kIdMovss)
            : (hasGp ? x86::Inst::kIdMovq : x86::Inst::kIdMovsd);
        emit(instruction, dst, src);
        return;
    }
    JIT_CHECKED(false);
}
