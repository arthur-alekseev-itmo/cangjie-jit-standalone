#pragma once

#include "CangjieRuntimeBindings.h"
#include <memory>
#include <string>

class CangjieRuntime {
public:
    CangjieRuntime(const std::string& location, bool defaultStackGrowEnabled, bool loggingEnabled) noexcept;
    ~CangjieRuntime();

    CangjieRuntimeBindings* GetBindings();
    bool IsStackGrowthEnabled() const noexcept;

private:
    std::unique_ptr<CangjieRuntimeBindings> bindings;
    bool stackGrowEnabled;
    void InitRuntime(bool loggingEnabled);
};
