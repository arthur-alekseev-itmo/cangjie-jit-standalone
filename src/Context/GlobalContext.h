#pragma once

#include "Runtime/CangjieRuntime.h"
#include "Context/FunctionRegistry/FunctionRegistry.h"
#include "asmjit/asmjit.h"

struct GlobalContext {
    CangjieRuntime runtime;
    FunctionRegistry functions;

    asmjit::JitAllocator::CreateParams asmjitAllocatorParams;
    asmjit::JitRuntime asmjitRuntime;
};
