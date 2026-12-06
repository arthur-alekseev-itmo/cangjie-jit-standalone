#pragma once

#include "Types.h"

namespace Cangjie::CHIR {
class Function;
}

class FunctionEntry {
public:
    explicit FunctionEntry(Cangjie::CHIR::Function* function) : function(function) {}

    Cangjie::CHIR::Function* const function;
    CodeAddress stub = 0;
    CodeAddress target = 0;
};

