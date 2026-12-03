#include "StreamLogger.h"

#include "Visualization/Text/FunctionVisualizer.h"

void StreamLogger::Trace(std::string message) {
    if (config.logLevel == LogLevel::TRACE) {
        out << message << '\n';
    }
}

void StreamLogger::LogFunctionAnalysis(const Cangjie::CHIR::Function* function, const ValueNumeration* values,
    Liveness* liveness, ValuePlacement* placement) {
    if ((static_cast<uint8_t>(config.functionLogLevel) & static_cast<uint8_t>(FunctionLogLevel::ANALYSIS)) == 0) {
        return;
    }
    namespace Text = Diagnostics::Visualization::Text;
    Text::PrintFunction(out, *function, *liveness, *placement, false);
    out << "  lowered signature: ";
    Text::Print(out, values->GetSignature());
    out << '\n';
}
