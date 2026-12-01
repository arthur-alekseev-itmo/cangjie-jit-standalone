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
};
