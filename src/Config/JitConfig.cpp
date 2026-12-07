#include "Config/JitConfig.h"

#include <stdexcept>

JitConfig JitConfig::Parse(int argc, char** argv) {
    JitConfig config{
        .cliArgs = {{}, {"jit-program"}},
        .log = {},
        .runtimePath = "libcangjie-runtime.so"
    };
    if (argc > 0) {
        config.cliArgs.compilerArgs.emplace_back(argv[0]);
    }
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--") {
            for (++i; i < argc; ++i) {
                config.cliArgs.programArgs.emplace_back(argv[i]);
            }
            break;
        }
        if (arg.substr(0, 6) == "--jit-") {
            if (!config.HandleArg(arg)) {
                throw std::invalid_argument("Invalid JIT option: " + std::string(arg));
            }
        } else {
            config.cliArgs.compilerArgs.emplace_back(arg);
        }
    }
    return config;
}

bool JitConfig::HandleArg(std::string_view arg) {
    constexpr std::string_view runtimePathPrefix = "--jit-runtime-path=";
    if (arg == "--jit-stack-grow") {
        stackGrowEnabled = true;
    } else if (arg == "--jit-no-stack-grow") {
        stackGrowEnabled = false;
    } else if (arg == "--jit-log-asm") {
        log.functionLogLevel = log.functionLogLevel | FunctionLogLevel::ASM;
    } else if (arg == "--jit-log-analysis") {
        log.functionLogLevel = log.functionLogLevel | FunctionLogLevel::ANALYSIS;
    } else if (arg == "--jit-runtime-logging=ON") {
        log.runtimeLoggingEnabled = true;
    } else if (arg == "--jit-runtime-logging=OFF") {
        log.runtimeLoggingEnabled = false;
    } else if (arg.size() > runtimePathPrefix.size() && arg.substr(0, runtimePathPrefix.size()) == runtimePathPrefix) {
        runtimePath = arg.substr(runtimePathPrefix.size());
    } else {
        return false;
    }
    return true;
}
