#include "Codegen/Runner.h"
#include "Config/JitConfig.h"
#include "FrontendBindings/CompilerFrontend.h"
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) try {
    auto config = JitConfig::Parse(argc, argv);
    auto frontend = CompilerFrontend();
    const auto packages = frontend.RunFrontend(config.cliArgs.compilerArgs);
    if (packages.empty()) {
        return 1;
    }
    std::cout << "Got " << packages.size() << " CHIR packages" << std::endl;
    config.builder = &frontend.GetBuilder();
    Runner(config).Run(packages);
    return 0;
}
catch (const std::invalid_argument& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
