#include "ValuePlacement.h"

#include "JitAssert.h"
#include "cangjie/CHIR/IR/Value/Value.h"

#include <utility>

ValuePlacement::ValuePlacement(ValueNumeration numeration, std::vector<Location> locations, size_t stackSize)
    : numeration(std::move(numeration)), locations(std::move(locations)), stackSize(stackSize) {
    JIT_ASSERT(this->locations.size() == this->numeration.GetValueCount());
}

Location& ValuePlacement::GetLocation(LowValID valueId) noexcept {
    JIT_ASSERT(valueId < locations.size());
    return locations[valueId];
}

Location& ValuePlacement::GetLocation(const CHIR::Value* value) noexcept {
    return GetLocation(numeration.GetId(value));
}

size_t ValuePlacement::GetStackSize() noexcept {
    return stackSize;
}
