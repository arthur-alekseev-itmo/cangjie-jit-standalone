#include "CangjieRuntime.h"
#include "Runtime/CangjieRuntimeBindings.h"
#include <JitAssert.h>

#include <cstdlib>
#include <string_view>
#include <iostream>
#include <dlfcn.h>

CangjieRuntime::CangjieRuntime(
    const std::string& location,
    bool defaultStackGrowEnabled,
    bool loggingEnabled
) noexcept : stackGrowEnabled(defaultStackGrowEnabled) {
    if (const char* value = std::getenv("cjStackGrow")) {
        const std::string_view mode(value);
        if (mode == "1") {
            stackGrowEnabled = true;
        } else if (mode == "0") {
            stackGrowEnabled = false;
        } else {
            std::cerr << "JIT: cjStackGrow must be 0 or 1\n";
            std::exit(1);
        }
    } else if (setenv("cjStackGrow", IsStackGrowthEnabled() ? "1" : "0", 0) != 0) {
        std::cerr << "JIT: cannot configure runtime stack growth\n";
        std::exit(1);
    }

    const auto lib = dlopen(location.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        const char* error = dlerror();
        std::cerr << "Unable to locate RT at path: " << location << std::endl;
        std::cerr << error << std::endl;
        std::exit(1);
    }
 
    bindings = std::make_unique<CangjieRuntimeBindings>(lib);
    InitRuntime(loggingEnabled);
    Dl_info runtime_info{};
    const auto runtime_directory = dladdr(reinterpret_cast<void*>(bindings->GetInitRuntime()), &runtime_info) &&
        runtime_info.dli_fname ? std::filesystem::path(runtime_info.dli_fname).parent_path() : std::filesystem::path{};
    package_loader = std::make_unique<NativePackageLoader>(*bindings, runtime_directory);
}

void CangjieRuntime::InitRuntime(bool loggingEnabled) {
    RuntimeParam param{};
    param.logParam.logLevel = loggingEnabled ? RTLOG_VERBOSE : RTLOG_OFF;
    const auto initStatus = bindings->GetInitRuntime()(&param);
    JIT_ASSERT(initStatus == E_OK);
}

CangjieRuntime::~CangjieRuntime() {
    bindings->GetFiniRuntime()();
    // Keep package metadata mapped until the runtime collector has stopped.
    package_loader.reset();
}

CangjieRuntimeBindings* CangjieRuntime::GetBindings() {
    return bindings.get();
}

bool CangjieRuntime::IsStackGrowthEnabled() const noexcept {
    return stackGrowEnabled;
}
