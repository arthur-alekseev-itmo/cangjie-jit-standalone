#include "ArgPlacement.h"
#include "Codegen/Function/LowerSignature.h"

Location ArgPlacement::GetLocation(size_t loweredParameterIndex) const {
    return parameterLocations.at(loweredParameterIndex);
}
