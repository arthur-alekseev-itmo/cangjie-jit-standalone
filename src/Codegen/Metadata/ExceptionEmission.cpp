#include "ExceptionEmission.h"

#include "Codegen/Function/PublishFunction.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Utils/BinaryUtils.h"

namespace {

using CatchSelectors = std::unordered_map<uintptr_t, uint8_t>;

JitMetadata::PcOffset ToFunctionOffset(size_t codeOffset) {
    return static_cast<JitMetadata::PcOffset>(BinaryUtils::Relative32(PublishFunction::PREFIX_SIZE, codeOffset));
}

JitMetadata::ExceptionRange BuildCallRange(const FunctionContext& context, const ExceptionCallSite& site) {
    const auto landingPad = context.landingPads.find(site.handler);
    JIT_ASSERT(landingPad != context.landingPads.end());
    return {ToFunctionOffset(site.begin), ToFunctionOffset(site.end), ToFunctionOffset(landingPad->second), {}};
}

uint8_t GetOrAddCatchSelector(JitMetadata::ExceptionTable& table, CatchSelectors& selectors, uintptr_t typeAddress) {
    const auto [selector, inserted] = selectors.try_emplace(typeAddress, 0);
    if (!inserted) {
        return selector->second;
    }

    JIT_CHECKED(table.catchTypes.size() < UINT8_MAX);
    table.catchTypes.emplace_back(typeAddress
        ? std::optional<JitMetadata::TypeRef>{JitMetadata::RuntimeTypeAddress{typeAddress}} : std::nullopt);
    selector->second = static_cast<uint8_t>(table.catchTypes.size());
    return selector->second;
}

std::vector<JitMetadata::CatchAction> BuildCatchActions(
    const FunctionContext& context,
    const CHIR::Block& handler,
    JitMetadata::ExceptionTable& table,
    CatchSelectors& selectors
) {
    const auto& types = handler.GetExceptions();
    if (types.empty()) {
        const auto catchAllSelector = GetOrAddCatchSelector(table, selectors, 0);
        return {{catchAllSelector}};
    }

    auto& loader = context.global->runtime.GetPackageLoader();
    std::vector<JitMetadata::CatchAction> catches;
    catches.reserve(types.size());
    for (const auto* type : types) {
        const auto typeAddress = type ? reinterpret_cast<uintptr_t>(loader.ResolveClass(*type)) : 0;
        catches.push_back({GetOrAddCatchSelector(table, selectors, typeAddress)});
    }
    return catches;
}

} // namespace

namespace ExceptionEmission {

void BindLandingPad(FunctionContext& context, const CHIR::Block& block) {
    auto& assembler = context.codegen.assembler;
    JIT_CHECKED(context.landingPads.emplace(&block, assembler.offset()).second);
    // Unwinding may bypass normal cleanup of outgoing stack arguments.
    namespace x86 = asmjit::x86;
    assembler.lea(x86::rsp, x86::ptr(x86::rbp, -static_cast<int32_t>(context.metadata.stackMap.frameSize)));
}

void RecordCall(FunctionContext& context, size_t begin, const CHIR::Block* handler) {
    if (handler) {
        JIT_ASSERT(handler->IsLandingPadBlock());
        context.exceptionCalls.push_back({begin, context.codegen.assembler.offset(), handler});
    }
}

void Finalize(FunctionContext& context) {
    if (context.exceptionCalls.empty()) {
        return;
    }
    auto& table = context.metadata.exceptions.emplace();
    table.ranges.reserve(context.exceptionCalls.size());
    CatchSelectors selectors;
    std::unordered_map<const CHIR::Block*, size_t> firstRangeByHandler;
    for (const auto& site : context.exceptionCalls) {
        auto range = BuildCallRange(context, site);
        const auto [firstRange, inserted] = firstRangeByHandler.try_emplace(site.handler, table.ranges.size());
        range.catches = inserted
            ? BuildCatchActions(context, *site.handler, table, selectors)
            : table.ranges[firstRange->second].catches;
        table.ranges.push_back(std::move(range));
    }
}

} // namespace ExceptionEmission
