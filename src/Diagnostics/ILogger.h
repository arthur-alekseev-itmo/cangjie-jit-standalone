#pragma once

#include <string>

namespace Cangjie::CHIR {
class Function;
}

class ValueNumeration;
class Liveness;
class ValuePlacement;

class ILogger {
public:
    virtual ~ILogger() = default;
    virtual void Trace(std::string message) = 0;
    virtual void LogFunctionAnalysis(
        const Cangjie::CHIR::Function* function,
        const ValueNumeration* values,
        Liveness* liveness,
        ValuePlacement* placement
    ) = 0;
};
