#include "CallingConvention.h"
#include "JitAssert.h"
#include "Utils/AddressUtils.h"

#include <array>
#include <cstdint>

namespace {
constexpr std::array<GPRegisterType, 6> ARGUMENT_REGISTERS = {
    GPRegisterType::RDI, GPRegisterType::RSI, GPRegisterType::RDX,
    GPRegisterType::RCX, GPRegisterType::R8, GPRegisterType::R9,
};
constexpr size_t SIMD_REGISTER_COUNT = 8;
constexpr size_t STACK_SLOT_SIZE = sizeof(uint64_t);
constexpr size_t STACK_ALIGNMENT = 16;

Location PlaceParameter(const LoweredType& type, size_t& gpIndex, size_t& simdIndex, size_t& stackIndex) {
    const auto width = SystemVCallingConvention::GetOperandWidth(type.bitWidth);
    if (type.kind == LoweredParamTypeKind::FLOAT) {
        if (simdIndex < SIMD_REGISTER_COUNT) {
            return Location::SimdRegister(simdIndex++, width);
        }
    } else if (gpIndex < ARGUMENT_REGISTERS.size()) {
        const auto index = gpIndex++;
        return Location::GpRegister(index, ARGUMENT_REGISTERS[index], width);
    }
    return Location::IncomingStack(stackIndex++);
}

Location PlaceReturn(const LoweredType& type) {
    const auto width = SystemVCallingConvention::GetOperandWidth(type.bitWidth);
    if (type.kind == LoweredParamTypeKind::FLOAT) {
        return Location::SimdRegister(0, width);
    }
    return Location::GpRegister(0, GPRegisterType::RAX, width);
}
} // namespace

OperandWidth SystemVCallingConvention::GetOperandWidth(uint32_t bitWidth) {
    switch (bitWidth) {
        case 1:
        case 8: return OperandWidth::BYTE;
        case 16: return OperandWidth::WORD;
        case 32: return OperandWidth::DWORD;
        case 64: return OperandWidth::QWORD;
        default: JIT_FAIL("unsupported ABI operand width");
    }
}

ArgPlacement SystemVCallingConvention::GetPlacement(const LoweredSignature& sig) {
    size_t stackIndex = 0;
    size_t gpIndex = 0;
    size_t simdIndex = 0;
    ArgPlacement result {
        .parameterLocations = {},
        .returnLocation = std::nullopt,
        .stackSize = 0,
    };
    result.parameterLocations.reserve(sig.params.size());
    for (const auto& param : sig.params) {
        result.parameterLocations.push_back(PlaceParameter(param.abiType, gpIndex, simdIndex, stackIndex));
    }
    if (sig.directReturnType) {
        result.returnLocation = PlaceReturn(*sig.directReturnType);
    }
    result.stackSize = AddressUtils::Align(stackIndex * STACK_SLOT_SIZE, STACK_ALIGNMENT);
    return result;
}
