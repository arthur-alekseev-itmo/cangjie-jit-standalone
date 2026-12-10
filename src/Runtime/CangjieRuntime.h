#pragma once

#include "Codegen/Metadata/ModuleMetadata.h"
#include "CangjieRuntimeBindings.h"
#include "NativePackageLoader.h"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct GlobalContext;

namespace Cangjie::CHIR {
class ClassDef;
class Package;
}

class CangjieRuntime {
public:
    CangjieRuntime(const std::string& location, bool defaultStackGrowEnabled, bool loggingEnabled) noexcept;
    ~CangjieRuntime();

    void PublishClasses(const std::vector<Cangjie::CHIR::Package*>& packages, GlobalContext& context);
    MapleRuntime::TypeInfo* ResolveClass(const Cangjie::CHIR::ClassType& type);
    uintptr_t GetStringLiteralBacking(std::string_view bytes);
    CangjieRuntimeBindings* GetBindings();
    NativePackageLoader& GetPackageLoader() noexcept { return *package_loader; }
    bool IsStackGrowthEnabled() const noexcept;

private:
    std::unique_ptr<CangjieRuntimeBindings> bindings;
    std::unique_ptr<NativePackageLoader> package_loader;
    JitMetadata::NativeModuleMetadata localClassMetadata;
    std::unordered_map<const Cangjie::CHIR::ClassDef*, std::optional<size_t>> localClassIndices;
    // Each key views the payload of its owned RawArray backing.
    std::unordered_map<std::string_view, std::unique_ptr<const std::byte[]>> stringLiteralBackings;
    bool stackGrowEnabled;
    void InitRuntime(bool loggingEnabled);
};
