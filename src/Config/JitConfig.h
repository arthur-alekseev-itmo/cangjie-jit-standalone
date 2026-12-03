#pragma once

#include "Diagnostics/LoggingConfig.h"
#include "Types.h"
#include "cangjie/CHIR/CHIR.h"
#include "cangjie/CHIR/IR/CHIRBuilder.h"

using namespace Cangjie;

struct JitConfig {
    LoggingConfig log;
    RuntimePath runtimePath;
    CHIR::CHIRBuilder* builder;
    // Must match the runtime and loaded AOT libraries before emitting stack maps.
    bool stackGrowEnabled = true;
};
