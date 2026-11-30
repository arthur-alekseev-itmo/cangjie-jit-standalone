#pragma once

#include "cangjie/CHIR/CHIR.h"
#include "Types.h"

using namespace Cangjie;

enum CompilationState { COMPILING, STUBBED, COMPILED };

class FunctionEntry {
public:
    /// Creates a FunctionEntry with COMPILING state and nulls as adresses
    FunctionEntry CreateUncompiled();

    /// State transition to STUBBED
    void SetStubbed(CodeAddress stubAddress);

    /// State transition to COMPILED
    void SetCompiled(CodeAddress functionAddress);

    /// Gets address available to call
    CodeAddress GetAddress();

private:
    CHIR::Function* function;
    CompilationState state;
    CodeAddress stubAddress;
    CodeAddress functionAddress;
};

