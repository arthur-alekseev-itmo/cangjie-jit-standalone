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

    const auto* type = value.kind == LoweredValueKind::FRAME_STORAGE ? value.storage_type : value.value->GetType();
    const auto& layout = context.types.GetValueLayout(type);
    JIT_CHECKED(layout.size.has_value() && layout.alignment.has_value());
    alignment = *layout.alignment;
    // Even zero-sized addressable objects need a distinct frame address.
    return value.kind == LoweredValueKind::FRAME_STORAGE && *layout.size == 0 ? alignment : *layout.size;
}

void StackRegAlloc::TryPlaceValue(const LoweredValue& value) {
    size_t alignment;
    const auto size = GetLoweredValueSize(value, alignment);
    const auto* type = value.kind == LoweredValueKind::FRAME_STORAGE ? value.storage_type :
        (value.kind == LoweredValueKind::LOCAL ? value.value->GetType() :
        (value.param->kind == LoweredParamKind::ORIGINAL ? value.param->param->GetType() : nullptr));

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

ValuePlacement StackRegAlloc::Run(const LoweredFunctionBody& body) {
    stackLayout.clear();
    stackTop = sizeof(uint64_t);
    std::vector<Location> locations;
    locations.reserve(numeration.GetValueCount());
    const auto place = [&](LowValID id) {
        JIT_CHECKED(id == locations.size());
        TryPlaceValue(numeration.GetValue(id));
        locations.push_back(Location::Stack(stackLayout.back().offset));
    };
    for (LowValID id = 0; id < numeration.GetLocalOffset(); ++id) {
        place(id);
    }
    // LowerBody assigns local IDs in block/instruction definition order.
    for (const auto& block : body.blocks) {
        for (const auto& instruction : block.instructions) {
            for (auto def : instruction.defs) {
                place(numeration.GetBodyId(def));
            }
        }
    }
    JIT_CHECKED(locations.size() == numeration.GetValueCount());
    return ValuePlacement(numeration, std::move(locations), stackTop);
}

