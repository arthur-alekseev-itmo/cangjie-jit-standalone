#pragma once

#include <cstdio>
#include <cstdlib>

[[noreturn]] inline void ReportJitInvariantFailure(const char* file, int line, const char* condition, const char* message) noexcept {
    std::fprintf(stderr, "JIT internal error at %s:%d: %s (%s)\n", file, line, message, condition);
    std::abort();
}

#define JIT_CHECKED(condition) \
    do { \
        if (!(condition)) { \
            ::Cangjie::JIT::X86_64::ReportJitInvariantFailure(__FILE__, __LINE__, #condition, "check failed"); \
        } \
    } while (false)

#ifndef NDEBUG
#define JIT_ASSERT(condition) JIT_CHECKED(condition)
#else
#define JIT_ASSERT(condition) static_cast<void>(sizeof(static_cast<bool>(condition)))
#endif

#define JIT_FAIL(message) \
    ::Cangjie::JIT::X86_64::ReportJitInvariantFailure(__FILE__, __LINE__, "false", message)

