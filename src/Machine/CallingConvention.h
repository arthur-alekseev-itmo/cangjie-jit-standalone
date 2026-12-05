#pragma once

#include "Machine/Lowering/Lowering.h"
#include "ArgPlacement.h"

class SystemVCallingConvention final {
public:
    static ArgPlacement GetPlacement(const LoweredSignature& sig);
    static OperandWidth GetOperandWidth(uint32_t bitWidth);
};
