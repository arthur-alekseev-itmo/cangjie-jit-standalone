#include "Context/GlobalContext.h"
#include "RegAlloc.h"
#include "JitAssert.h"

#include "Utils/AddressUtils.h"

size_t StackRegAlloc::GetLoweredValueSize(const LoweredValue& value, size_t& alignment) const {
    if (value.kind == LoweredValueKind::PARAM) {
        const auto bits = value.param->abiType.bitWidth;
        const size_t size = (bits + 7u) / 8u;
        alignment = size;
        return size;
    }

    const auto& layout = context.types.Get(value.value->GetType());
    JIT_ASSERT(layout.size.has_value() && layout.alignment.has_value());
    alignment = *layout.alignment;
    return *layout.size;
}

void StackRegAlloc::TryPlaceValue(const LoweredValue& value) {
    size_t alignment;
    const auto size = GetLoweredValueSize(value, alignment);
    const auto* type = value.kind == LoweredValueKind::LOCAL
        ? value.value->GetType()
        : (value.param->kind == LoweredParamKind::ORIGINAL ? value.param->param->GetType() : nullptr);

    auto offset = AddressUtils::Align(stackTop, alignment);
    const auto frameObject = FrameObject {
        .offset = offset,
        .size = size,
        .alignment = alignment,
        .type = type
    };

    stackLayout.emplace_back(std::move(frameObject));
    stackTop = offset + size;
}

ValuePlacement StackRegAlloc::Run(CHIR::Function*) {
    stackLayout.clear();
    stackTop = sizeof(uint64_t);
    std::vector<Location> locations;
    locations.reserve(numeration.GetValueCount());
    for (LowValID id = 0; id < numeration.GetValueCount(); id++) {
        TryPlaceValue(numeration.GetValue(id));
        locations.push_back(Location::Stack(stackLayout.back().offset));
    }
    return ValuePlacement(numeration, std::move(locations), stackTop);
}

