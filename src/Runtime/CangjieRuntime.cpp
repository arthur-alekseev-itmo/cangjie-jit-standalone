#include "CangjieRuntime.h"

#include <dlfcn.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <utility>

#include "Context/GlobalContext.h"
#include "JitAssert.h"
#include "Utils/TypeUtils.h"
#include "cangjie/CHIR/IR/Package.h"
#include "cangjie/CHIR/IR/Type/ClassDef.h"
#include "cangjie/CHIR/IR/Value/Value.h"
#include "cangjie/Mangle/CHIRTypeManglingUtils.h"
#include "cangjie/Utils/ConstantsUtils.h"

namespace {

namespace CHIR = Cangjie::CHIR;
constexpr uint8_t CLASS_TYPE_KIND = 0x80;
constexpr uint8_t INTERFACE_TYPE_KIND = 0x81;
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
    std::optional<JitMetadata::TypeRef> superclass;
    std::vector<size_t> dependents;
    std::vector<const CHIR::ClassType*> interfaces;
};

bool SupportsLocalClass(const CHIR::ClassDef& definition, CHIR::CHIRBuilder& builder) {
    const auto* type = definition.GetType();
    if (type->IsGenericRelated() || type->IsLocalRegion(builder) || type->IsAutoEnv() || definition.GetFinalizer()) {
        return false;
    }

    return definition.IsInterface() || definition.GetSuperClassDef();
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

bool ResolveSuperclass(
    ClassCandidate& candidate,
    const LocalClassIndices& localIndices,
    std::vector<ClassCandidate>& candidates,
    NativePackageLoader& packages
) {
    const auto* parent = candidate.definition.GetSuperClassDef();
    if (!parent) {
        return true;
    }
    const auto local = localIndices.find(parent);
    if (local != localIndices.end()) {
        if (!local->second) {
            return false;
        }
        const auto index = *local->second;
        candidates[index].dependents.push_back(*candidate.index);
        candidate.superclass = JitMetadata::LocalTypeIndex{static_cast<uint32_t>(index)};
        return true;
    }
    const bool isCoreClass = parent->GetPackageName() == Cangjie::CORE_PACKAGE_NAME;
    const bool isObject = parent->GetSrcCodeIdentifier() == Cangjie::OBJECT_NAME;
    if (!isCoreClass || !isObject) {
        return false;
    }
    if (auto native = ResolveNativeType(packages, *candidate.definition.GetSuperClassTy())) {
        candidate.superclass = *native;
        return true;
    }
    return false;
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
        const auto* classType = field.type->IsEnum() ? TypeUtils::ClassOptionPayload(field.type)
                                                     : TypeUtils::AsClassType(field.type);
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

void ResolveOptionFieldTypes(
    JitMetadata::NativeModuleMetadata& metadata,
    const std::vector<ClassCandidate>& candidates,
    const JitMetadata::ModuleMetadata& module,
    const CangjieRuntimeBindings& bindings
) {
    MapleRuntime::TypeTemplate* optionTemplate = nullptr;
    for (const auto& candidate : candidates) {
        if (!candidate.index) {
            continue;
        }
        for (size_t i = 0; i < candidate.payload.fields.size(); ++i) {
            if (!TypeUtils::ClassOptionPayload(candidate.payload.fields[i].type)) {
                continue;
            }
            if (!optionTemplate) {
                char name[] = "std.core.Option";
                optionTemplate = bindings.GetTypeTemplate()(name);
                if (!optionTemplate) {
                    throw std::runtime_error("Cangjie TypeTemplate not found: std.core:Option");
                }
            }
            const auto& ref = module.types[*candidate.index].fields[i].type;
            const auto* local = std::get_if<JitMetadata::LocalTypeIndex>(&ref);
            const auto address = local ? metadata.types.at(local->index)
                                       : std::get<JitMetadata::RuntimeTypeAddress>(ref).address;
            auto* payload = reinterpret_cast<MapleRuntime::TypeInfo*>(address);
            auto* option = bindings.GetCreateTypeInfo()(optionTemplate, 1, &payload);
            if (!option) {
                throw std::runtime_error("Cangjie TypeInfo creation failed: std.core:Option");
            }
            metadata.SetFieldType(*candidate.index, i, reinterpret_cast<uintptr_t>(option));
        }
    }
}

void CollectInterfaces(const CHIR::ClassDef& definition, std::vector<const CHIR::ClassType*>& interfaces) {
    if (const auto* parent = definition.GetSuperClassDef()) {
        CollectInterfaces(*parent, interfaces);
    }
    for (const auto* interfaceType : definition.GetImplementedInterfaceTys()) {
        if (std::find(interfaces.begin(), interfaces.end(), interfaceType) != interfaces.end()) {
            continue;
        }
        interfaces.push_back(interfaceType);
        CollectInterfaces(*interfaceType->GetClassDef(), interfaces);
    }
}

bool ResolveInterfaces(
    ClassCandidate& candidate,
    const LocalClassIndices& localIndices,
    std::vector<ClassCandidate>& candidates,
    NativePackageLoader& packages
) {
    CollectInterfaces(candidate.definition, candidate.interfaces);
    for (const auto* interfaceType : candidate.interfaces) {
        if (interfaceType->IsGenericRelated()) {
            return false;
        }
        const auto local = localIndices.find(interfaceType->GetClassDef());
        if (local == localIndices.end()) {
            if (!ResolveNativeType(packages, *interfaceType)) {
                return false;
            }
            continue;
        }
        if (!local->second) {
            return false;
        }
        candidates[*local->second].dependents.push_back(*candidate.index);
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

JitMetadata::TypeInfo BuildClassTypeInfo(ClassCandidate& candidate) {
    const auto& payload = candidate.payload;
    JitMetadata::TypeInfo record{};
    record.name = CHIR::GetTypeQualifiedName(*candidate.definition.GetType(), true);
    record.kind = candidate.definition.IsInterface() ? INTERFACE_TYPE_KIND : CLASS_TYPE_KIND;
    record.flags = payload.referenceOffsets.empty() ? 0 : HAS_REFERENCE_FIELDS;
    record.size = static_cast<uint32_t>(*payload.size);
    record.alignment = static_cast<uint32_t>(*payload.alignment);
    record.superclass = candidate.superclass;
    record.gcLayout.referenceOffsets.assign(payload.referenceOffsets.begin(), payload.referenceOffsets.end());
    record.fields = std::move(candidate.fields);
    return record;
}

void RemapClassIndex(JitMetadata::TypeRef& type, const std::vector<ClassCandidate>& candidates) {
    if (auto* local = std::get_if<JitMetadata::LocalTypeIndex>(&type)) {
        local->index = static_cast<uint32_t>(*candidates[local->index].index);
    }
}

std::vector<JitMetadata::TypeInfo> BuildClassTypeInfos(std::vector<ClassCandidate>& candidates) {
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
        if (candidate.superclass) {
            RemapClassIndex(*candidate.superclass, candidates);
        }
        for (auto& field : candidate.fields) {
            RemapClassIndex(field.type, candidates);
        }
        records.push_back(BuildClassTypeInfo(candidate));
    }
    return records;
}

JitMetadata::TypeRef DispatchTypeRef(
    const CHIR::ClassDef& definition,
    const LocalClassIndices& indices,
    CangjieRuntime& runtime
) {
    const auto local = indices.find(&definition);
    if (local != indices.end()) {
        JIT_ASSERT(local->second);
        return JitMetadata::LocalTypeIndex{static_cast<uint32_t>(*local->second)};
    }
    return JitMetadata::RuntimeTypeAddress{reinterpret_cast<uintptr_t>(runtime.ResolveClass(*definition.GetType()))};
}

void AppendDispatchTable(
    JitMetadata::ModuleMetadata& module,
    const ClassCandidate& candidate,
    const CHIR::ClassType& introducing,
    bool direct,
    const LocalClassIndices& indices,
    GlobalContext& context
) {
    const JitMetadata::TypeRef target = JitMetadata::LocalTypeIndex{static_cast<uint32_t>(*candidate.index)};
    JitMetadata::ExtensionData extension{};
    extension.target = target;
    extension.interfaceType = DispatchTypeRef(*introducing.GetClassDef(), indices, context.runtime);
    extension.direct = direct;
    extension.dispatchUpToDate = true;
    const auto& table = candidate.definition.GetDefVTable().GetExpectedTypeVTable(introducing);
    for (const auto& slot : table.GetVirtualMethods()) {
        auto* method = slot.GetVirtualMethod();
        if (method->IsPureAbstract()) {
            extension.methodSlots.push_back(0);
            extension.methodOuterTypes.push_back(target);
            continue;
        }
        const auto entry = method->IsImportedFunc() ? context.runtime.GetPackageLoader().Resolve(
                                                          method->GetPackageName(),
                                                          method->GetIdentifierWithoutPrefix()
                                                      )
                                                    : context.functions.Request(context, method);
        extension.methodSlots.push_back(entry);
        const auto* owner = method->GetParentCustomTypeDef();
        extension.methodOuterTypes.push_back(
            DispatchTypeRef(static_cast<const CHIR::ClassDef&>(*owner), indices, context.runtime)
        );
    }
    module.types[*candidate.index].innerExtensions.push_back({static_cast<uint32_t>(module.extensions.size())});
    module.extensions.push_back(std::move(extension));
}

void AppendClassDispatch(
    JitMetadata::ModuleMetadata& module,
    const ClassCandidate& candidate,
    const LocalClassIndices& indices,
    GlobalContext& context
) {
    std::vector<const CHIR::ClassDef*> ancestors;
    for (auto* type = &candidate.definition; type && !type->GetType()->IsAny(); type = type->GetSuperClassDef()) {
        ancestors.push_back(type);
    }
    for (auto it = ancestors.rbegin(); it != ancestors.rend(); ++it) {
        const bool direct = *it == candidate.definition.GetSuperClassDef();
        AppendDispatchTable(module, candidate, *(*it)->GetType(), direct, indices, context);
    }
    const auto directInterfaces = candidate.definition.GetImplementedInterfaceTys();
    for (const auto* interfaceType : candidate.interfaces) {
        const bool direct = std::find(directInterfaces.begin(), directInterfaces.end(), interfaceType) !=
            directInterfaces.end();
        AppendDispatchTable(module, candidate, *interfaceType, direct, indices, context);
    }
    auto& record = module.types[*candidate.index];
    JIT_CHECKED(record.innerExtensions.size() < 0x4000);
    record.inheritedExtensionCount = static_cast<uint16_t>(record.innerExtensions.size());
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

void CangjieRuntime::PublishClasses(
    const std::vector<CHIR::Package*>& packages,
    GlobalContext& context
) {
    JIT_ASSERT(localClassIndices.empty());
    std::vector<ClassCandidate> candidates;
    for (const auto* package : packages) {
        for (const auto* definition : package->GetClasses()) {
            auto& index = localClassIndices[definition];
            if (!SupportsLocalClass(*definition, context.types.GetBuilder())) {
                continue;
            }
            const auto& payload = context.types.GetClassPayload(*definition->GetType());
            if (!payload.size || payload.fields.size() > UINT16_MAX) {
                continue;
            }
            index = candidates.size();
            candidates.push_back({*definition, payload, index, {}, {}, {}, {}});
        }
    }
    if (candidates.empty()) {
        return;
    }
    std::vector<size_t> rejected;
    for (auto& candidate : candidates) {
        if (!ResolveSuperclass(candidate, localClassIndices, candidates, *package_loader)) {
            RejectClass(candidate, rejected);
            continue;
        }
        if (!ResolveClassFields(candidate, localClassIndices, candidates, *package_loader) ||
            !ResolveInterfaces(candidate, localClassIndices, candidates, *package_loader)) {
            RejectClass(candidate, rejected);
        }
    }
    for (size_t i = 0; i < rejected.size(); ++i) {
        for (const auto dependent : candidates[rejected[i]].dependents) {
            RejectClass(candidates[dependent], rejected);
        }
    }

    JitMetadata::ModuleMetadata module;
    module.types = BuildClassTypeInfos(candidates);

    if (module.types.empty()) {
        return;
    }
    for (const auto& candidate : candidates) {
        if (candidate.index) {
            AppendClassDispatch(module, candidate, localClassIndices, context);
        }
    }
    localClassMetadata = module.Serialize(IsStackGrowthEnabled());
    ResolveOptionFieldTypes(localClassMetadata, candidates, module, *bindings);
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
