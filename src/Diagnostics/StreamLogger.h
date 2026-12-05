#pragma once

#include "ILogger.h"
#include "LoggingConfig.h"
#include "asmjit/core/logger.h"

#include <iosfwd>

class StreamLogger final : public ILogger {
public:
    StreamLogger(std::ostream& out, LoggingConfig config);

    void Trace(std::string message) override;
    void ConfigureAsmJitLog(asmjit::CodeHolder& code, const Cangjie::CHIR::Function* function) override;
    void LogFunctionAnalysis(
        const Cangjie::CHIR::Function* function,
        const LoweredFunctionBody& body,
        const ValueNumeration* values,
        Liveness* liveness,
        ValuePlacement* placement
    ) override;

private:
    class AssemblyLogger final : public asmjit::Logger {
    public:
        explicit AssemblyLogger(std::ostream& out);

    private:
        asmjit::Error _log(const char* data, size_t size) noexcept override;
        std::ostream& out;
    };

    bool IsFunctionLoggingEnabled(FunctionLogLevel level) const noexcept;

    std::ostream& out;
    LoggingConfig config;
    AssemblyLogger assemblyLogger;
};
