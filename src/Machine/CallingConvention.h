#pragma once

#include "Codegen/Function/LowerSignature.h"
#include "ArgPlacement.h"

class SystemVCallingConvention final {
public:
    static ArgPlacement GetPlacement(const LoweredSignature& sig);
};
