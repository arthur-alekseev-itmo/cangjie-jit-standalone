#pragma once

#include "Types.h"

#include <filesystem>
#include <string_view>
#include <unordered_map>
#include <vector>

class CangjieRuntimeBindings;
namespace MapleRuntime {
class TypeInfo;
}
namespace Cangjie::CHIR {
class ClassType;
class Type;
}

class NativePackageLoader final {
public:
    NativePackageLoader(CangjieRuntimeBindings& bindings, std::filesystem::path runtime_directory);
    ~NativePackageLoader();

    CodeAddress Resolve(std::string_view package, std::string_view mangled_symbol);
    MapleRuntime::TypeInfo* ResolveClass(const Cangjie::CHIR::ClassType& type);
    MapleRuntime::TypeInfo* ResolveType(std::string_view package, const Cangjie::CHIR::Type& type);
    MapleRuntime::TypeInfo* ResolveUInt8ArrayType();

private:
    struct Library {
        std::string path;
        std::unordered_map<std::string, CodeAddress> symbols;
    };

    CangjieRuntimeBindings& bindings;
    std::vector<std::filesystem::path> search_paths;
    std::vector<Library> loaded_libraries;
    std::unordered_map<std::string, size_t> packages;
    MapleRuntime::TypeInfo* uint8_array_type{};

    size_t EnsurePackage(const std::string& package);
};
