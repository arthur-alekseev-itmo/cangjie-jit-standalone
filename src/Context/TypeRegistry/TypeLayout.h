#pragma once

#include "cangjie/CHIR/CHIR.h"

using namespace Cangjie;

struct FieldLayout {
    const std::string name;
    const CHIR::Type* type;
    size_t offset;
};

struct TypeLayout {
    size_t size = 0;
    size_t alignment = 1;
    std::vector<FieldLayout> fields;
    std::vector<size_t> referenceOffsets;
};

