#include "Runtime/CangjieRuntime.h"
#include "Context/FunctionRegistry/FunctionRegistry.h"

#pragma once

struct GlobalContext {
    CangjieRuntime runtime;
    FunctionRegistry functions;
};
