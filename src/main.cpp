#include "Codegen/Runner.h"
#include "Config/JitConfig.h"
#include "Diagnostics/LoggingConfig.h"
#include "FrontendBindings/CompilerFrontend.h"
#include "cangjie/CHIR/IR/CHIRBuilder.h"
#include <iostream>

JitConfig GetConfig(CHIR::CHIRBuilder& builder) {
    const auto config = JitConfig {
        .log = LoggingConfig {
            .functionLogLevel = FunctionLogLevel::ANALYSIS | FunctionLogLevel::ASM,
            .logLevel = LogLevel::OFF
        },
        .runtimePath = "libcangjie-runtime.so",
        .builder = &builder
    };
    return config;
}

int main(int argc, char** argv) {
    auto frontend = CompilerFrontend();
    const auto packages = frontend.RunFrontend(argc, argv);
    if (packages.empty()) {
        return 1;
    }
    std::cout << "Got " << packages.size() << " CHIR packages" << std::endl;
    Runner(GetConfig(frontend.GetBuilder())).Run(packages);
    return 0;
}
