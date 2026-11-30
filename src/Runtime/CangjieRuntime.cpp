#include "CangjieRuntime.h"
#include "Runtime/CangjieRuntimeBindings.h"
#include <JitAssert.h>

#include <iostream>
#include <dlfcn.h>

CangjieRuntime::CangjieRuntime(const std::string& location) noexcept {
    const auto lib = dlopen(location.c_str(), RTLD_NOW | RTLD_GLOBAL);
    if (!lib) {
        const char* error = dlerror();
        std::cerr << "Unable to locate RT at path: " << location << std::endl;
        std::cerr << error << std::endl;
        std::exit(1);
    }
 
    bindings = std::make_unique<CangjieRuntimeBindings>(lib);
    InitRuntime();
}

void CangjieRuntime::InitRuntime() {
    const auto param = RuntimeParam();
    const auto initStatus = bindings->GetInitRuntime()(&param);
    JIT_ASSERT(initStatus == E_OK);
}

CangjieRuntime::~CangjieRuntime() {
    bindings->GetFiniRuntime()();
}

CangjieRuntimeBindings* CangjieRuntime::GetBindings() {
    return bindings.get();
}
