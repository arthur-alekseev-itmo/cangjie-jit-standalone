#include "CangjieRuntime.h"
#include "Context/TypeRegistry/TypeRegistry.h"
#include "JitAssert.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Package.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"
#include "cangjie/Mangle/CHIRTypeManglingUtils.h"
#include "cangjie/Utils/ConstantsUtils.h"

#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <iostream>
#include <dlfcn.h>
#include <utility>

namespace {

namespace CHIR = Cangjie::CHIR;
constexpr uint8_t CLASS_TYPE_KIND = 0x80;
constexpr uint8_t HAS_REFERENCE_FIELDS = 0x1;

// Native RawArray<UInt8> stores its payload immediately after these two words.
struct StringLiteralBackingHeader {
    MapleRuntime::TypeInfo* typeInfo;
    uint64_t length;
};
static_assert(sizeof(StringLiteralBackingHeader) == 16);

using LocalClassIndices = std::unordered_map<const CHIR::ClassDef*, std::optional<size_t>>;

struct ClassCandidate {
    const CHIR::ClassDef& definition;
    const TypeLayout& payload;
    std::optional<size_t>& index;
    std::vector<JitMetadata::FieldLayout> fields;
    std::vector<size_t> dependents;
};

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

std::optional<JitMetadata::RuntimeTypeAddress> ResolveNativeType(NativePackageLoader& packages, const CHIR::Type& type) {
    try {
        const auto* info = type.IsClass()
            ? packages.ResolveClass(static_cast<const CHIR::ClassType&>(type))
            : packages.ResolveType(Cangjie::CORE_PACKAGE_NAME, type);
        return JitMetadata::RuntimeTypeAddress{reinterpret_cast<uintptr_t>(info)};
    } catch (const std::runtime_error&) {
        return std::nullopt;
    }
}

bool ResolveClassFields(
    ClassCandidate& candidate,
    const LocalClassIndices& localIndices,
    std::vector<ClassCandidate>& candidates,
    NativePackageLoader& packages
) {
    candidate.fields.reserve(candidate.payload.fields.size());
    for (const auto& field : candidate.payload.fields) {
        const auto offset = static_cast<uint32_t>(field.offset);
        const auto* classType = TypeUtils::AsClassType(field.type);
        const auto local = classType ? localIndices.find(classType->GetClassDef()) : localIndices.end();
        if (local == localIndices.end()) {
            const auto nativeType = ResolveNativeType(packages, classType ? *classType : *field.type);
            if (!nativeType) {
                return false;
            }
            candidate.fields.push_back({*nativeType, offset});
            continue;
        }
        if (!local->second) {
            return false;
        }
        const auto index = *local->second;
        candidates[index].dependents.push_back(*candidate.index);
        candidate.fields.push_back({JitMetadata::LocalTypeIndex{static_cast<uint32_t>(index)}, offset});
    }
    return true;
}

void RejectClass(ClassCandidate& candidate, std::vector<size_t>& rejected) {
    if (!candidate.index) {
        return;
    }
    rejected.push_back(*candidate.index);
    candidate.index.reset();
}

JitMetadata::TypeInfo BuildClassTypeInfo(ClassCandidate& candidate, JitMetadata::RuntimeTypeAddress superclass) {
    const auto& payload = candidate.payload;
    JitMetadata::TypeInfo record{};
    record.name = CHIR::GetTypeQualifiedName(*candidate.definition.GetType(), true);
    record.kind = CLASS_TYPE_KIND;
    record.flags = payload.referenceOffsets.empty() ? 0 : HAS_REFERENCE_FIELDS;
    record.size = static_cast<uint32_t>(*payload.size);
    record.alignment = static_cast<uint32_t>(*payload.alignment);
    record.superclass = superclass;
    record.gcLayout.referenceOffsets.assign(payload.referenceOffsets.begin(), payload.referenceOffsets.end());
    record.fields = std::move(candidate.fields);
    return record;
}

std::vector<JitMetadata::TypeInfo> BuildClassTypeInfos(
    std::vector<ClassCandidate>& candidates,
    JitMetadata::RuntimeTypeAddress superclass
) {
    size_t count = 0;
    for (auto& candidate : candidates) {
        if (candidate.index) {
            candidate.index = count++;
        }
    }
    std::vector<JitMetadata::TypeInfo> records;
    records.reserve(count);
    for (auto& candidate : candidates) {
        if (!candidate.index) {
            continue;
        }
        for (auto& field : candidate.fields) {
            if (auto* local = std::get_if<JitMetadata::LocalTypeIndex>(&field.type)) {
                local->index = static_cast<uint32_t>(*candidates[local->index].index);
            }
        }
        records.push_back(BuildClassTypeInfo(candidate, superclass));
    }
    return records;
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
    // Keep imported metadata, JIT metadata, and literal backing alive until the collector stops.
    package_loader.reset();
}

void CangjieRuntime::PublishClasses(const std::vector<CHIR::Package*>& packages, TypeRegistry& types) {
    JIT_ASSERT(localClassIndices.empty());
    std::vector<ClassCandidate> candidates;
    for (const auto* package : packages) {
        for (const auto* definition : package->GetClasses()) {
            auto& index = localClassIndices[definition];
            if (!SupportsLocalClass(*definition)) {
                continue;
            }
            const auto& payload = types.GetClassPayload(*definition->GetType());
            if (!payload.size || payload.fields.size() > UINT16_MAX) {
                continue;
            }
            index = candidates.size();
            candidates.push_back({*definition, payload, index, {}, {}});
        }
    }
    if (candidates.empty()) {
        return;
    }
    const auto superclass = ResolveNativeType(*package_loader, *candidates.front().definition.GetSuperClassTy());
    if (!superclass) {
        for (auto& candidate : candidates) {
            candidate.index.reset();
        }
        return;
    }

    std::vector<size_t> rejected;
    for (auto& candidate : candidates) {
        if (!ResolveClassFields(candidate, localClassIndices, candidates, *package_loader)) {
            RejectClass(candidate, rejected);
        }
    }
    for (size_t i = 0; i < rejected.size(); ++i) {
        for (const auto dependent : candidates[rejected[i]].dependents) {
            RejectClass(candidates[dependent], rejected);
        }
    }

    JitMetadata::ModuleMetadata module;
    module.types = BuildClassTypeInfos(candidates, *superclass);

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

uintptr_t CangjieRuntime::GetStringLiteralBacking(std::string_view bytes) {
    if (bytes.size() > std::numeric_limits<uint32_t>::max()) {
        throw std::length_error("Cangjie string literal exceeds the 32-bit byte length limit");
    }
    if (const auto found = stringLiteralBackings.find(bytes); found != stringLiteralBackings.end()) {
        return reinterpret_cast<uintptr_t>(found->second.get());
    }

    auto* typeInfo = package_loader->ResolveUInt8ArrayType();
    std::unique_ptr<std::byte[]> backing(new std::byte[sizeof(StringLiteralBackingHeader) + bytes.size()]);
    new (backing.get()) StringLiteralBackingHeader{typeInfo, bytes.size()};
    auto* payload = backing.get() + sizeof(StringLiteralBackingHeader);
    if (!bytes.empty()) {
        std::memcpy(payload, bytes.data(), bytes.size());
    }
    const std::string_view storedBytes(reinterpret_cast<const char*>(payload), bytes.size());
    const auto literal = stringLiteralBackings.try_emplace(storedBytes, std::move(backing)).first;
    return reinterpret_cast<uintptr_t>(literal->second.get());
}

CangjieRuntimeBindings* CangjieRuntime::GetBindings() {
    return bindings.get();
}

bool CangjieRuntime::IsStackGrowthEnabled() const noexcept {
    return stackGrowEnabled;
}
