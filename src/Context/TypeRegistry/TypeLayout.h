#pragma once

#include "cangjie/CHIR/CHIR.h"
#include <optional>

using namespace Cangjie;

struct FieldLayout {
    const std::string name;
    const CHIR::Type* type;
    size_t offset;
};

struct TypeLayout {
    std::optional<size_t> size = 0;
    std::optional<size_t> alignment = 1;
    std::vector<FieldLayout> fields;
    std::vector<size_t> referenceOffsets;
};

