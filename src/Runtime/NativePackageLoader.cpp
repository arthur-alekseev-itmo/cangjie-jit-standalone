#include "NativePackageLoader.h"

#include "CangjieRuntimeBindings.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"
#include "cangjie/CHIR/IR/Type/Type.h"
#include "cangjie/Mangle/CHIRTypeManglingUtils.h"
#include "cangjie/Utils/ConstantsUtils.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <utility>

namespace fs = std::filesystem;

namespace {
std::vector<std::string> LibraryNames(std::string_view package) {
    if (package.substr(0, 4) == "std.") {
        return {"libcangjie-std-" + std::string(package.substr(4)) + ".so"};
    }
    std::string suffix;
    if (const auto sep = package.find("::"); sep != std::string_view::npos) {
        suffix = "@" + std::string(package.substr(0, sep));
        package.remove_prefix(sep + 2);
    }
    std::vector<std::string> names{"lib" + std::string(package) + suffix + ".so"};
    if (const auto dot = package.find('.'); dot != std::string_view::npos) {
        names.push_back("lib" + std::string(package.substr(0, dot)) + suffix + ".so");
    }
    return names;
}

void AppendEnvironmentPaths(std::vector<fs::path>& paths, const char* key) {
    if (const char* value = std::getenv(key)) {
        std::string_view remaining(value);
        while (!remaining.empty()) {
            const auto colon = remaining.find(':');
            if (colon != 0) {
                paths.emplace_back(remaining.substr(0, colon));
            }
            if (colon == std::string_view::npos) {
                break;
            }
            remaining.remove_prefix(colon + 1);
        }
    }
}
} // namespace

NativePackageLoader::NativePackageLoader(CangjieRuntimeBindings& bindings, fs::path runtime_directory)
    : bindings(bindings) {
    if (!runtime_directory.empty()) {
        search_paths.push_back(std::move(runtime_directory));
    }
    if (const char* home = std::getenv("CANGJIE_HOME")) {
        search_paths.push_back(fs::path(home) / "runtime/lib/linux_x86_64_cjnative");
    }
    AppendEnvironmentPaths(search_paths, "LD_LIBRARY_PATH");
    AppendEnvironmentPaths(search_paths, "LIBRARY_PATH");
    search_paths.emplace_back(".");
}

NativePackageLoader::~NativePackageLoader() {
    for (auto it = loaded_libraries.rbegin(); it != loaded_libraries.rend(); ++it) {
        if (const auto status = bindings.GetUnloadLibrary()(it->path.c_str()); status != E_OK) {
            std::fprintf(stderr, "JIT: could not unload Cangjie package library %s (%d)\n", it->path.c_str(), status);
        }
    }
}

size_t NativePackageLoader::EnsurePackage(const std::string& package) {
    if (const auto found = packages.find(package); found != packages.end()) {
        return found->second;
    }
    for (const auto& name : LibraryNames(package)) {
        for (const auto& directory : search_paths) {
            std::error_code error;
            const auto path = fs::canonical(directory / name, error);
            if (error || !fs::is_regular_file(path, error)) {
                continue;
            }
            const auto existing = std::find_if(loaded_libraries.begin(), loaded_libraries.end(),
                [&](const Library& library) { return library.path == path.native(); });
            const auto index = static_cast<size_t>(existing - loaded_libraries.begin());
            if (existing == loaded_libraries.end()) {
                loaded_libraries.push_back({path.string(), {}});
                const auto status = bindings.GetLoadLibrary()(loaded_libraries.back().path.c_str());
                if (status != E_OK) {
                    loaded_libraries.pop_back();
                    throw std::runtime_error("Cangjie package load failed: " + path.string() +
                        " (status " + std::to_string(status) + ')');
                }
            }
            packages.emplace(package, index);
            return index;
        }
    }
    throw std::runtime_error("Cangjie package library not found: " + package);
}

CodeAddress NativePackageLoader::Resolve(std::string_view package, std::string_view mangled_symbol) {
    auto& library = loaded_libraries[EnsurePackage(std::string(package))];
    std::string name(mangled_symbol);
    if (const auto found = library.symbols.find(name); found != library.symbols.end()) {
        return found->second;
    }
    const auto address = reinterpret_cast<CodeAddress>(bindings.GetFindSymbol()(library.path.c_str(), name.c_str()));
    if (!address) {
        throw std::runtime_error("Cangjie symbol not found: " + name + " in " + library.path);
    }
    library.symbols.emplace(std::move(name), address);
    return address;
}

MapleRuntime::TypeInfo* NativePackageLoader::ResolveClass(const Cangjie::CHIR::ClassType& type) {
    return ResolveType(type.GetClassDef()->GetPackageName(), type);
}

MapleRuntime::TypeInfo* NativePackageLoader::ResolveType(std::string_view package, const Cangjie::CHIR::Type& type) {
    EnsurePackage(std::string(package));
    const auto mangled_name = Cangjie::CHIR::GetTypeQualifiedName(type, true);
    auto* info = bindings.GetTypeByName()(mangled_name.c_str());
    if (!info) {
        throw std::runtime_error("Cangjie TypeInfo not found: " + mangled_name);
    }
    return info;
}

MapleRuntime::TypeInfo* NativePackageLoader::ResolveUInt8ArrayType() {
    if (uint8_array_type) {
        return uint8_array_type;
    }
    EnsurePackage(Cangjie::CORE_PACKAGE_NAME);
    char name[] = "RawArray";
    auto* arrayTemplate = bindings.GetTypeTemplate()(name);
    if (!arrayTemplate) {
        throw std::runtime_error("Cangjie TypeTemplate not found: RawArray");
    }
    auto* component = bindings.GetTypeByName()("UInt8");
    if (!component) {
        throw std::runtime_error("Cangjie TypeInfo not found: UInt8");
    }
    uint8_array_type = bindings.GetCreateTypeInfo()(arrayTemplate, 1, &component);
    if (!uint8_array_type) {
        throw std::runtime_error("Cangjie TypeInfo creation failed: RawArray<UInt8>");
    }
    return uint8_array_type;
}
