#pragma once

#include <Cangjie.h>
#include <cstdint>
#include <string_view>

namespace MapleRuntime {
class TypeInfo;
class TypeTemplate;
}

using SymbolName = std::string_view;
using TypeInfoLookupFunction = MapleRuntime::TypeInfo* (*)(const char*);
using TypeTemplateLookupFunction = MapleRuntime::TypeTemplate* (*)(char*);
using TypeInfoCreationFunction = MapleRuntime::TypeInfo* (*)(MapleRuntime::TypeTemplate*, uint32_t, MapleRuntime::TypeInfo**);
using TypeUUIDFunction = uint32_t (*)(MapleRuntime::TypeInfo*);

class CangjieRuntimeBindings {
public:
    CangjieRuntimeBindings(void* runtime);
    CangjieRuntimeBindings(const CangjieRuntimeBindings&) = delete;
    CangjieRuntimeBindings& operator=(const CangjieRuntimeBindings&) = delete;

    #define JIT_RUNTIME_FUNCTION(name, type, symbol, required) type Get##name() const noexcept;
    #include "CangjieRuntimeFunctions.inc"
    #undef JIT_RUNTIME_FUNCTION

private:
    #define JIT_RUNTIME_FUNCTION(name, type, symbol, required) type name##_;
    #include "CangjieRuntimeFunctions.inc"
    #undef JIT_RUNTIME_FUNCTION
};
