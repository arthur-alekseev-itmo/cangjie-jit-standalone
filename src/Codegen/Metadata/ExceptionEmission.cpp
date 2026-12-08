#include "ExceptionEmission.h"

#include "Codegen/Function/PublishFunction.h"
#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Utils/BinaryUtils.h"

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
    std::unordered_map<uintptr_t, uint8_t> selectors;
    std::unordered_map<const CHIR::Block*, size_t> first_range;
    const auto offset = [](size_t pc) {
        return static_cast<JitMetadata::PcOffset>(BinaryUtils::Relative32(PublishFunction::PREFIX_SIZE, pc));
    };
    for (const auto& site : context.exceptionCalls) {
        JitMetadata::ExceptionRange range{offset(site.begin), offset(site.end),
            offset(context.landingPads.at(site.handler)), {}};
        const auto [first, inserted] = first_range.try_emplace(site.handler, table.ranges.size());
        if (!inserted) {
            range.catches = table.ranges[first->second].catches;
        } else {
            auto types = site.handler->GetExceptions();
            if (types.empty()) {
                types.push_back(nullptr); // A finally landing pad catches all types.
            }
            for (const auto* type : types) {
                const auto address = type
                    ? reinterpret_cast<uintptr_t>(context.global->runtime.GetPackageLoader().ResolveClass(*type)) : 0;
                auto [it, new_type] = selectors.try_emplace(address, 0);
                if (new_type) {
                    JIT_CHECKED(table.catchTypes.size() < UINT8_MAX);
                    table.catchTypes.emplace_back(address ?
                        std::optional<JitMetadata::TypeRef>{JitMetadata::RuntimeTypeAddress{address}} : std::nullopt);
                    it->second = static_cast<uint8_t>(table.catchTypes.size());
                }
                range.catches.push_back({it->second});
            }
        }
        table.ranges.push_back(std::move(range));
    }
}

} // namespace ExceptionEmission
