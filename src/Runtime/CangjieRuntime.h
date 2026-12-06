#pragma once

#include "CangjieRuntimeBindings.h"
#include "NativePackageLoader.h"
#include <memory>
#include <string>

class CangjieRuntime {
public:
    CangjieRuntime(const std::string& location, bool defaultStackGrowEnabled, bool loggingEnabled) noexcept;
    ~CangjieRuntime();

    CangjieRuntimeBindings* GetBindings();
    NativePackageLoader& GetPackageLoader() noexcept { return *package_loader; }
    bool IsStackGrowthEnabled() const noexcept;

private:
    std::unique_ptr<CangjieRuntimeBindings> bindings;
    std::unique_ptr<NativePackageLoader> package_loader;
    bool stackGrowEnabled;
    void InitRuntime(bool loggingEnabled);
};
