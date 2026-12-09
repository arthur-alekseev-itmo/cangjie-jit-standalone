#include "CangjieRuntime.h"
#include "Context/TypeRegistry/TypeRegistry.h"
#include "JitAssert.h"
#include "cangjie/CHIR/IR/Package.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"
#include "cangjie/Mangle/CHIRTypeManglingUtils.h"
#include "cangjie/Utils/ConstantsUtils.h"

#include <cstdlib>
#include <stdexcept>
#include <string_view>
#include <iostream>
#include <dlfcn.h>

namespace {

namespace CHIR = Cangjie::CHIR;
constexpr uint8_t CLASS_TYPE_KIND = 0x80;

bool SupportsLocalClass(const CHIR::ClassDef& definition) {
    if (!definition.IsClass() || definition.IsAbstract()) {
        return false;
    }

    const auto* type = definition.GetType();
    if (type->IsGenericRelated() || type->IsLocalRegion() || type->IsAutoEnv() || definition.GetFinalizer()) {
        return false;
    }

    const auto* superclass = definition.GetSuperClassDef();
    const bool isCoreSuperclass = superclass && superclass->GetPackageName() == Cangjie::CORE_PACKAGE_NAME;
    const bool hasObjectSuperclass = isCoreSuperclass && superclass->GetSrcCodeIdentifier() == Cangjie::OBJECT_NAME;
    if (!hasObjectSuperclass) {
        return false;
    }

    return definition.GetImplementedInterfacesNum() == 0;
}

JitMetadata::TypeInfo BuildClassTypeInfo(const CHIR::ClassType& type, const TypeLayout& payload,
    NativePackageLoader& packages, MapleRuntime::TypeInfo* superclass) {
    JitMetadata::TypeInfo record{};
    record.name = CHIR::GetTypeQualifiedName(type, true);
    record.kind = CLASS_TYPE_KIND;
    record.size = static_cast<uint32_t>(*payload.size);
    record.alignment = static_cast<uint32_t>(*payload.alignment);
    record.superclass = JitMetadata::RuntimeTypeAddress{reinterpret_cast<uintptr_t>(superclass)};
    record.fields.reserve(payload.fields.size());
    for (const auto& field : payload.fields) {
        const auto* fieldTypeInfo = packages.ResolveType(Cangjie::CORE_PACKAGE_NAME, *field.type);
        const auto typeAddress = JitMetadata::RuntimeTypeAddress{reinterpret_cast<uintptr_t>(fieldTypeInfo)};
        record.fields.push_back({typeAddress, static_cast<uint32_t>(field.offset)});
    }
    return record;
}

} // namespace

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
    // Keep imported and JIT metadata alive until the runtime collector has stopped.
    package_loader.reset();
}

void CangjieRuntime::PublishClasses(const std::vector<CHIR::Package*>& packages, TypeRegistry& types) {
    JIT_ASSERT(localClassIndices.empty());
    JitMetadata::ModuleMetadata module;
    MapleRuntime::TypeInfo* objectTypeInfo = nullptr;
    for (const auto* package : packages) {
        for (const auto* definition : package->GetClasses()) {
            auto& index = localClassIndices[definition];
            if (!SupportsLocalClass(*definition)) {
                continue;
            }
            const auto& type = *definition->GetType();
            const auto& payload = types.GetClassPayload(type);
            if (!payload.size) {
                continue;
            }
            if (!objectTypeInfo) {
                objectTypeInfo = package_loader->ResolveClass(*definition->GetSuperClassTy());
            }
            index = module.types.size();
            module.types.push_back(BuildClassTypeInfo(type, payload, *package_loader, objectTypeInfo));
        }
    }

    if (module.types.empty()) {
        return;
    }
    localClassMetadata = module.Serialize(IsStackGrowthEnabled());
    for (const auto address : localClassMetadata.types) {
        bindings->GetTypeUUID()(reinterpret_cast<MapleRuntime::TypeInfo*>(address));
    }
}

MapleRuntime::TypeInfo* CangjieRuntime::ResolveClass(const CHIR::ClassType& type) {
    const auto local = localClassIndices.find(type.GetClassDef());
    if (local == localClassIndices.end()) {
        return package_loader->ResolveClass(type);
    }
    if (!local->second) {
        throw std::invalid_argument("unsupported JIT class metadata: " + CHIR::GetTypeQualifiedName(type, true));
    }
    return reinterpret_cast<MapleRuntime::TypeInfo*>(localClassMetadata.types[*local->second]);
}

CangjieRuntimeBindings* CangjieRuntime::GetBindings() {
    return bindings.get();
}

bool CangjieRuntime::IsStackGrowthEnabled() const noexcept {
    return stackGrowEnabled;
}
