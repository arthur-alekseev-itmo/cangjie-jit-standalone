#include "Config/JitConfig.h"
#include "Context/GlobalContext.h"
#include "Diagnostics/StreamLogger.h"
#include "cangjie/CHIR/IR/Package.h"
#include <vector>

#pragma once

using namespace Cangjie;

class Runner {
public:
    explicit Runner(const JitConfig& config);

    /// Find and run main
    int Run(const std::vector<CHIR::Package*>& packages);

private:
    StreamLogger logger;
    GlobalContext context;
    CodeAddress PrepareEntrypoint(const std::vector<CHIR::Package*>& packages);
    CHIR::Function* LocateEntrypoint(const std::vector<CHIR::Package*>& packages);
    int ExecuteMain(CodeAddress address);
};
