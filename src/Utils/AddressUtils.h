#pragma once

#include <stdlib.h>

class AddressUtils final {
public:
    static inline size_t Align(size_t size, size_t alignment) {
        return (size + alignment - 1) & ~(alignment - 1);
    }
};
