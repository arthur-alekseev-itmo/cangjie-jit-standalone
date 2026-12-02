#pragma once

#include "Context/FunctionContext.h"
#include "Location.h"

class MemoryUtils final {
public:
    static void Move(
        FunctionContext* context,
        const Location& from,
        const Location& to,
        OperandWidth width,
        GPRegisterType workbench
    );
};
