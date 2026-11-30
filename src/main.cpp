#include "Codegen/Runner.h"
#include "Config/JitConfig.h"
#include "Diagnostics/LoggingConfig.h"
#include "FrontendBindings/CompilerFrontend.h"
#include <iostream>

JitConfig GetConfig() {
    const auto config = JitConfig {
        .log = LoggingConfig {
            .functionLogLevel = FunctionLogLevel::NONE,
            .logLevel = LogLevel::OFF
        },
        .runtimePath = "libcangjie-runtime.so"
    };
    return config;
}

int main(int argc, char** argv) {
    const auto packages = CompilerFrontend().RunFrontend(argc, argv);
    std::cout << "Got " << packages.size() << " CHIR packages" << std::endl;
    Runner(GetConfig()).Run(packages);
    return 0;
}
