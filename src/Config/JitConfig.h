#pragma once

#include "Diagnostics/LoggingConfig.h"
#include "Types.h"

struct JitConfig {
    LoggingConfig log;
    Path runtimePath;
};
