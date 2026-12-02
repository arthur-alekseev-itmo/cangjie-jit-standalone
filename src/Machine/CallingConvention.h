#pragma once

#include "Machine/Lowering.h"
#include "ArgPlacement.h"

class SystemVCallingConvention final {
public:
    static ArgPlacement GetPlacement(const LoweredSignature& sig);
};
