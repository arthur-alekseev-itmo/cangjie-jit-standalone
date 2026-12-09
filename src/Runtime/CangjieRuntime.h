#pragma once

#include "Codegen/Metadata/ModuleMetadata.h"
#include "CangjieRuntimeBindings.h"
#include "NativePackageLoader.h"
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

class TypeRegistry;

namespace Cangjie::CHIR {
class ClassDef;
class Package;
}

class CangjieRuntime {
public:
    CangjieRuntime(const std::string& location, bool defaultStackGrowEnabled, bool loggingEnabled) noexcept;
    ~CangjieRuntime();

    void PublishClasses(const std::vector<Cangjie::CHIR::Package*>& packages, TypeRegistry& types);
    MapleRuntime::TypeInfo* ResolveClass(const Cangjie::CHIR::ClassType& type);
    CangjieRuntimeBindings* GetBindings();
    NativePackageLoader& GetPackageLoader() noexcept { return *package_loader; }
    bool IsStackGrowthEnabled() const noexcept;

private:
    std::unique_ptr<CangjieRuntimeBindings> bindings;
    std::unique_ptr<NativePackageLoader> package_loader;
    JitMetadata::NativeModuleMetadata localClassMetadata;
    std::unordered_map<const Cangjie::CHIR::ClassDef*, std::optional<size_t>> localClassIndices;
    bool stackGrowEnabled;
    void InitRuntime(bool loggingEnabled);
};
