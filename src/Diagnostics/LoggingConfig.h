#include <stdint.h>

#pragma once

enum class FunctionLogLevel : uint8_t {
    NONE = 0,
    ASM = 1 << 0,
    METADATA = 1 << 1,
    ANALYSIS = 1 << 2,
};

enum class LogLevel : uint8_t {
    OFF = 0,
    ERROR = 1,
    WARNING = 2,
    TRACE = 3,
};

struct LoggingConfig {
    FunctionLogLevel functionLogLevel = FunctionLogLevel::NONE;
    LogLevel logLevel = LogLevel::OFF;
};

