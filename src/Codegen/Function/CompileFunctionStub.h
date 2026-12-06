#pragma once

#include "Types.h"

struct GlobalContext;
class FunctionEntry;

class CompileFunctionStub final {
public:
    static CodeAddress Compile(GlobalContext& context, FunctionEntry& entry);
};
