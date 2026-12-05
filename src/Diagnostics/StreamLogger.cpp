#include "StreamLogger.h"

#include "Visualization/Text/FunctionVisualizer.h"
#include "asmjit/core/formatter.h"

#include <ostream>

StreamLogger::AssemblyLogger::AssemblyLogger(std::ostream& out) : out(out) {
    addFlags(asmjit::FormatFlags::kNone);
}

asmjit::Error StreamLogger::AssemblyLogger::_log(const char* data, size_t size) noexcept {
    if (size == SIZE_MAX) {
        size = std::char_traits<char>::length(data);
    }
    try {
        return out.write(data, size) ? asmjit::kErrorOk : asmjit::kErrorInvalidState;
    } catch (...) {
        // AsmJit's sink is noexcept; translate exceptions from the stream buffer.
        return asmjit::kErrorInvalidState;
    }
}

StreamLogger::StreamLogger(std::ostream& out, LoggingConfig config)
    : out(out), config(config), assemblyLogger(out) {}

void StreamLogger::Trace(std::string message) {
    if (config.logLevel == LogLevel::TRACE) {
        out << message << '\n';
    }
}

bool StreamLogger::IsFunctionLoggingEnabled(FunctionLogLevel level) const noexcept {
    return (static_cast<uint8_t>(config.functionLogLevel) & static_cast<uint8_t>(level)) != 0;
}

void StreamLogger::ConfigureAsmJitLog(asmjit::CodeHolder& code, const Cangjie::CHIR::Function* function) {
    if (IsFunctionLoggingEnabled(FunctionLogLevel::ASM)) {
        out << "\nassembly for " << function->GetIdentifier() << ":\n";
        code.setLogger(&assemblyLogger);
    }
}

void StreamLogger::LogFunctionAnalysis(const Cangjie::CHIR::Function* function, const ValueNumeration* values,
    Liveness* liveness, ValuePlacement* placement) {
    if (!IsFunctionLoggingEnabled(FunctionLogLevel::ANALYSIS)) {
        return;
    }
    namespace Text = Diagnostics::Visualization::Text;
    Text::PrintFunction(out, *function, *liveness, *placement, false);
    out << "  lowered signature: ";
    Text::Print(out, values->GetSignature());
    out << '\n';
    if (function->GetBody()) {
        Text::PrintLoweredBody(out, LowerBody(function));
    }
}
