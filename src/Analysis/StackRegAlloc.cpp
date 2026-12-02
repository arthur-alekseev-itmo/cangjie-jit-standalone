#include "Context/GlobalContext.h"
#include "RegAlloc.h"
#include "JitAssert.h"

#include "Utils/AddressUtils.h"

void StackRegAlloc::TryPlaceValue(const CHIR::Value* value) {
    const auto& typeLayout = context.types.Get(value->GetType());
    JIT_ASSERT(typeLayout.size.has_value() && typeLayout.alignment.has_value());
    auto offset = AddressUtils::Align(stackTop, *typeLayout.alignment);
    const auto frameObject = FrameObject {
        .offset = offset,
        .size = *typeLayout.size,
        .alignment = *typeLayout.alignment,
        .type = value->GetType()
    };

    stackLayout.emplace_back(std::move(frameObject));
    stackTop = offset + *typeLayout.size;
}

ValuePlacement StackRegAlloc::Run(CHIR::Function* function) {
    stackLayout.clear();
    stackTop = 0;
    std::vector<Location> locations;
    locations.reserve(numeration.GetValueCount());
    for (Id id = 0; id < numeration.GetValueCount(); id++) {
        TryPlaceValue(numeration.GetValue(id));
        locations.push_back(Location::Stack(stackLayout.back().offset));
    }
    return ValuePlacement(numeration, std::move(locations), stackTop);
}

