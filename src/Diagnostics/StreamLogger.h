#pragma once

#include "ILogger.h"
#include "LoggingConfig.h"

#include <iosfwd>

class StreamLogger final : public ILogger {
public:
    StreamLogger(std::ostream& out, LoggingConfig config) : out(out), config(config) {}

    void Trace(std::string message) override;
    void LogFunctionAnalysis(
        const Cangjie::CHIR::Function* function,
        const ValueNumeration* values,
        Liveness* liveness,
        ValuePlacement* placement
    ) override;

private:
    std::ostream& out;
    LoggingConfig config;
};
