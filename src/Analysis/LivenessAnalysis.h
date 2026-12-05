#pragma once

#include "Liveness.h"
#include "Machine/Lowering/LoweredInstruction.h"
#include "ValueNumeration.h"

class LivenessAnalysis final {
public:
    static Liveness Run(const ValueNumeration& numeration, const LoweredFunctionBody& body);
};
