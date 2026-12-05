#pragma once

#include "asmjit/core/codeholder.h"

#include <string>

namespace Cangjie::CHIR {
class Function;
}

class ValueNumeration;
class Liveness;
class ValuePlacement;
struct LoweredFunctionBody;

class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void Trace(std::string message) = 0;
    virtual void ConfigureAsmJitLog(asmjit::CodeHolder& code, const Cangjie::CHIR::Function* function) = 0;
    virtual void LogFunctionAnalysis(
        const Cangjie::CHIR::Function* function,
        const LoweredFunctionBody& body,
        const ValueNumeration* values,
        Liveness* liveness,
        ValuePlacement* placement
    ) = 0;
};
