#pragma once

#include "Types.h"
#include <vector>
#include <stdint.h>

class BitSet final {
public:
    bool Contains(Id value) const;
    void Set(Id value, bool present);
    std::vector<Id> GetValues() const;
    bool UnionWith(const BitSet& other);

    bool operator==(const BitSet& other) const;
    bool operator!=(const BitSet& other) const { return !(*this == other); }

private:
    std::vector<uint64_t> _elements;
    size_t _elementCount = 0;
};
