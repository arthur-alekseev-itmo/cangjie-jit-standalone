#include "ArgPlacement.h"

Location ArgPlacement::GetLocation(size_t index) const {
    return parameterLocations.at(index);
}
