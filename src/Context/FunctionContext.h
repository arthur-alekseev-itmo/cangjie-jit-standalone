#pragma once

#include "Context/GlobalContext.h"

struct FunctionContext {
    CHIR::Function* function;
    GlobalContext* global;
};
