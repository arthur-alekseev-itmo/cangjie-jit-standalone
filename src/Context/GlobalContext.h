#pragma once

#include "Context/TypeRegistry/TypeRegistry.h"
#include "Runtime/CangjieRuntime.h"
#include "Context/FunctionRegistry/FunctionRegistry.h"
#include "asmjit/asmjit.h"

class ILogger;

struct GlobalContext {
    CangjieRuntime runtime;
    FunctionRegistry functions;
    TypeRegistry types;

    asmjit::JitAllocator::CreateParams asmjitAllocatorParams;
    asmjit::JitRuntime asmjitRuntime;
    ILogger& logger;
};
