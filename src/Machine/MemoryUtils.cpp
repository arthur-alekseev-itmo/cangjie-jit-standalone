#include "MemoryUtils.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"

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
    JIT_ASSERT(index < static_cast<unsigned>(GPRegisterType::COUNT));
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
        JIT_ASSERT(reg->index < 16);
        return x86::xmm(static_cast<uint32_t>(reg->index));
    }
    if (const auto* stack = location.AsStack()) {
        if (stack->base == Location::StackBase::Rsp) {
            JIT_ASSERT(stack->index <= maxDisplacement);
            return x86::ptr(x86::rsp, static_cast<int32_t>(stack->index), bytes);
        }
        return x86::ptr(x86::rbp, MemoryUtils::FrameDisplacement(location, bytes), bytes);
    }
    const auto* incoming = location.AsIncomingStack();
    JIT_ASSERT(incoming->index <= (maxDisplacement - incomingBase) / sizeof(uint64_t));
    const auto displacement = incomingBase + incoming->index * sizeof(uint64_t);
    return x86::ptr(x86::rbp, static_cast<int32_t>(displacement), bytes);
}

void MoveOperands(x86::Assembler& assembler, const Operand& src, const Operand& dst,
    OperandWidth width, GPRegisterType workbench) {
    const auto emit = [&assembler](auto instruction, const auto&... operands) {
        JIT_CHECKED(!assembler.emit(instruction, operands...));
    };

    const bool fromXmm = src.isReg(RegType::kX86_Xmm);
    const bool toXmm = dst.isReg(RegType::kX86_Xmm);
    const bool fromGp = src.isReg() && !fromXmm;
    const bool toGp = dst.isReg() && !toXmm;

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
        const Operand input = fromGp ? Operand(x86::gpd(src.id())) : src;
        emit(x86::Inst::kIdPinsrw, dst, input, 0);
        return;
    }
    if (width == OperandWidth::WORD && fromXmm && toGp) {
        emit(x86::Inst::kIdPextrw, x86::gpd(dst.id()), src, 0);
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
    JIT_FAIL("unsupported move operands");
}

uint32_t OperandBytes(OperandWidth width) {
    JIT_ASSERT(width < OperandWidth::COUNT);
    return 1u << static_cast<unsigned>(width);
}

x86::Gp MaterializeAddress(x86::Assembler& assembler, const Location& address, GPRegisterType address_register) {
    const auto reg = GpOperand(address_register, OperandWidth::QWORD);
    const auto source = ToOperand(address, OperandWidth::QWORD, sizeof(uint64_t));
    if (source != reg) {
        MoveOperands(assembler, source, reg, OperandWidth::QWORD, address_register);
    }
    return reg;
}

void CopyBytes(
    x86::Assembler& assembler,
    const x86::Gp& from,
    int32_t from_offset,
    const x86::Gp& to,
    int32_t to_offset,
    size_t size
) {
    JIT_ASSERT(size <= static_cast<size_t>(std::numeric_limits<int32_t>::max()));
    constexpr OperandWidth widths[]{OperandWidth::QWORD, OperandWidth::DWORD, OperandWidth::WORD, OperandWidth::BYTE};
    for (auto width : widths) {
        const auto bytes = OperandBytes(width);
        const auto scratch = GpOperand(GPRegisterType::R10, width);
        for (; size >= bytes; size -= bytes) {
            assembler.mov(scratch, x86::ptr(from, from_offset, bytes));
            assembler.mov(x86::ptr(to, to_offset, bytes), scratch);
            from_offset += bytes;
            to_offset += bytes;
        }
    }
}

std::optional<SizedMemoryAddress> MakeScalarAccess(const MemoryAddress& address, size_t size) {
    switch (size) {
        case 0: return std::nullopt;
        case 1: return SizedMemoryAddress{address, OperandWidth::BYTE};
        case 2: return SizedMemoryAddress{address, OperandWidth::WORD};
        case 4: return SizedMemoryAddress{address, OperandWidth::DWORD};
        case 8: return SizedMemoryAddress{address, OperandWidth::QWORD};
        default: JIT_FAIL("memory operation requires a scalar-width value");
    }
}
} // namespace

void MemoryUtils::Move(FunctionContext* context, const Location& from, const Location& to,
    OperandWidth width, GPRegisterType workbench) {
    const auto bytes = OperandBytes(width);
    MoveOperands(context->codegen.assembler, ToOperand(from, width, bytes), ToOperand(to, width, bytes), width, workbench);
}

void MemoryUtils::MoveImmediate(FunctionContext* context, uint64_t bits, const Location& to,
    OperandWidth width, GPRegisterType workbench) {
    auto& assembler = context->codegen.assembler;
    const auto bytes = OperandBytes(width);
    const auto destination = ToOperand(to, width, bytes);
    if (width != OperandWidth::QWORD) {
        bits &= (uint64_t{1} << (8 * bytes)) - 1;
    }
    const auto value = __builtin_bit_cast(int64_t, bits);
    // A memory destination only accepts a sign-extended imm32 for a 64-bit move.
    const bool wideImmediate = width == OperandWidth::QWORD &&
        (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max());
    if (to.AsSimdRegister() || (destination.isMem() && wideImmediate)) {
        const auto scratch = GpOperand(workbench, width);
        JIT_CHECKED(!assembler.mov(scratch, value));
        MoveOperands(assembler, scratch, destination, width, workbench);
        return;
    }
    JIT_CHECKED(!assembler.emit(x86::Inst::kIdMov, destination, asmjit::Imm(value)));
}

void MemoryUtils::Load(
    FunctionContext* context,
    const MemoryAddress& from,
    const Location& to,
    OperandWidth width,
    GPRegisterType address_register
) {
    auto& assembler = context->codegen.assembler;
    const auto bytes = OperandBytes(width);
    const auto base = MaterializeAddress(assembler, from.base, address_register);
    MoveOperands(
        assembler,
        x86::ptr(base, from.displacement, bytes),
        ToOperand(to, width, bytes),
        width,
        address_register
    );
}

void MemoryUtils::Store(
    FunctionContext* context,
    const Location& from,
    const MemoryAddress& to,
    OperandWidth width,
    GPRegisterType address_register,
    GPRegisterType workbench
) {
    JIT_ASSERT(address_register != workbench);
    auto& assembler = context->codegen.assembler;
    const auto bytes = OperandBytes(width);
    const auto base = MaterializeAddress(assembler, to.base, address_register);
    MoveOperands(assembler, ToOperand(from, width, bytes), x86::ptr(base, to.displacement, bytes), width, workbench);
}

std::optional<SizedMemoryAddress> MemoryUtils::ResolveScalarAccess(FunctionContext* context, const CHIR::Value& address) {
    if (const auto* field = GetRematerializedFieldAddress(address)) {
        return ResolveScalarFieldAccess(context, *field->GetBase(), field->GetPath());
    }
    JIT_ASSERT(address.GetType()->IsRef());
    const auto* type = ::TypeUtils::StripRef(address.GetType());
    const auto& layout = context->global->types.Get(type);
    if (!layout.referenceOffsets.empty()) {
        const auto* local = address.IsLocalVar() ? static_cast<const CHIR::LocalVar*>(&address) : nullptr;
        if (!local || local->GetExpr()->GetExprKind() != CHIR::ExprKind::ALLOCATE ||
            type->IsClass() || (context->signature.indirectReturn && local == context->function->GetReturnValue())) {
            JIT_FAIL("memory operation on managed storage requires a known local frame slot");
        }
    } else if (type->IsRef()) {
        JIT_FAIL("copying a stack address through memory requires stack pointer tracking");
    }
    JIT_ASSERT(layout.size.has_value());
    return MakeScalarAccess({context->placement.GetLocation(&address)}, *layout.size);
}

std::optional<SizedMemoryAddress> MemoryUtils::ResolveScalarFieldAccess(
    FunctionContext* context, const CHIR::Value& base, const std::vector<uint64_t>& path
) {
    const auto* type = ::TypeUtils::StripRef(base.GetType());
    if (!type->IsClass() || path.size() != 1) {
        JIT_FAIL("field access requires a direct class field");
    }

    auto& types = context->global->types;
    const auto& payload = types.GetClassPayload(static_cast<const CHIR::ClassType&>(*type));
    if (!payload.size) {
        JIT_FAIL("field access requires a class with primitive fields");
    }
    JIT_ASSERT(path.front() < payload.fields.size());
    const auto& field = payload.fields[path.front()];
    const auto offset = static_cast<int32_t>(TypeRegistry::OBJECT_HEADER_SIZE + field.offset);
    return MakeScalarAccess({context->placement.GetLocation(&base), offset}, *types.Get(field.type).size);
}

int32_t MemoryUtils::FrameDisplacement(const Location& location, size_t size, size_t offset) {
    const auto* slot = location.AsStack();
    constexpr auto max_displacement = static_cast<size_t>(std::numeric_limits<int32_t>::max());
    JIT_ASSERT(slot && slot->base == Location::StackBase::Frame && offset <= size);
    const auto remaining = size - offset;
    JIT_ASSERT(remaining <= max_displacement && slot->index <= max_displacement - remaining);
    return -static_cast<int32_t>(slot->index + remaining);
}

void MemoryUtils::CopyFromAddress(FunctionContext* context, const Location& address, const Location& to, size_t size) {
    if (size != 0) {
        auto& assembler = context->codegen.assembler;
        const auto base = MaterializeAddress(assembler, address, GPRegisterType::R11);
        CopyBytes(assembler, base, 0, x86::rbp, FrameDisplacement(to, size), size);
    }
}

void MemoryUtils::CopyToAddress(FunctionContext* context, const Location& from, const Location& address, size_t size) {
    if (size != 0) {
        auto& assembler = context->codegen.assembler;
        const auto base = MaterializeAddress(assembler, address, GPRegisterType::R11);
        CopyBytes(assembler, x86::rbp, FrameDisplacement(from, size), base, 0, size);
    }
}

void MemoryUtils::CopyFrameField(
    FunctionContext* context,
    const Location& from,
    size_t object_size,
    size_t field_offset,
    const Location& to,
    size_t field_size
) {
    JIT_ASSERT(field_offset <= object_size && field_size <= object_size - field_offset);
    CopyBytes(
        context->codegen.assembler,
        x86::rbp,
        FrameDisplacement(from, object_size, field_offset),
        x86::rbp,
        FrameDisplacement(to, field_size),
        field_size
    );
}
