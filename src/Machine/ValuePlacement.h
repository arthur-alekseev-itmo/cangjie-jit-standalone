#pragma once

#include "Analysis/ValueNumeration.h"
#include "Location.h"
#include "cangjie/CHIR/IR/Value/Value.h"

#include <vector>

class ValuePlacement {
public:
    ValuePlacement(ValueNumeration numeration, std::vector<Location> locations, size_t stackSize);
    Location& GetLocation(Id valueId) noexcept;
    Location& GetLocation(CHIR::Value* value) noexcept;
    Location& GetLocation(CHIR::Parameter* value) noexcept;
    Location& GetLocation(CHIR::LocalVar* value) noexcept;

    size_t GetStackSize() noexcept;

private:
    ValueNumeration numeration;
    size_t stackSize;
    std::vector<Location> locations;
};
