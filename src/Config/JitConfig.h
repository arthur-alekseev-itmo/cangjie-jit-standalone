#pragma once

#include "Diagnostics/LoggingConfig.h"
#include "Types.h"
#include "cangjie/CHIR/CHIR.h"
#include "cangjie/CHIR/IR/CHIRBuilder.h"
#include <string>
#include <string_view>
#include <vector>

using namespace Cangjie;

struct CliArgs {
    std::vector<std::string> compilerArgs;
    std::vector<std::string> programArgs;
};

struct JitConfig {
    CliArgs cliArgs;
    LoggingConfig log;
    RuntimePath runtimePath;
    CHIR::CHIRBuilder* builder = nullptr;
    bool stackGrowEnabled = true;

    static JitConfig Parse(int argc, char** argv);

private:
    bool HandleArg(std::string_view arg);
};
