#include "ValueLocations.h"

#include "JitAssert.h"
#include "cangjie/CHIR/IR/Value/Value.h"

#include <utility>

ValueLocations::ValueLocations(ValueNumeration numeration, std::vector<Location> locations, size_t stackSize)
    : numeration(std::move(numeration)), locations(std::move(locations)), stackSize(stackSize) {
    JIT_ASSERT(this->locations.size() == this->numeration.GetValueCount());
}

Location& ValueLocations::GetLocation(Id valueId) noexcept {
    JIT_ASSERT(valueId < locations.size());
    return locations[valueId];
}

Location& ValueLocations::GetLocation(CHIR::Value* value) noexcept {
    return GetLocation(numeration.GetId(value));
}

Location& ValueLocations::GetLocation(CHIR::Parameter* value) noexcept {
    return GetLocation(static_cast<CHIR::Value*>(value));
}

Location& ValueLocations::GetLocation(CHIR::LocalVar* value) noexcept {
    return GetLocation(static_cast<CHIR::Value*>(value));
}

size_t ValueLocations::GetStackSize() noexcept {
    return stackSize;
}
