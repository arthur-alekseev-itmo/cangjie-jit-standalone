#include "CangjieRuntimeBindings.h"
#include <dlfcn.h>
#include <cstdlib>
#include <iostream>

CangjieRuntimeBindings::CangjieRuntimeBindings(void* runtime) {
    #define JIT_RUNTIME_FUNCTION(name, type, symbol, required) \
        name##_ = reinterpret_cast<type>(dlsym(runtime, symbol)); \
        if (required && !name##_) { \
            std::cerr << "Unable to resolve runtime symbol " << symbol << ": " << dlerror() << std::endl; \
            std::exit(1); \
        }
    #include "CangjieRuntimeFunctions.inc"
    #undef JIT_RUNTIME_FUNCTION
}

#define JIT_RUNTIME_FUNCTION(name, type, symbol, required) \
    type CangjieRuntimeBindings::Get##name() const noexcept { return name##_; }
#include "CangjieRuntimeFunctions.inc"
#undef JIT_RUNTIME_FUNCTION
