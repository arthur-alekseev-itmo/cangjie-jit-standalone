#pragma once

#include <optional>
#include <vector>
#include "Machine/Location.h"
#include "Codegen/Function/LowerSignature.h"

struct ArgPlacement {
    std::vector<Location> parameterLocations;
    std::optional<Location> returnLocation;
    size_t stackSize;

    Location GetLocation(size_t loweredParameterIndex) const;
};
