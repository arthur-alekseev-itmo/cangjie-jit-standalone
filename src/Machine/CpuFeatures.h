#pragma once

#include "asmjit/core/cpuinfo.h"

inline bool HasF16C() noexcept {
    const auto& features = asmjit::CpuInfo::host().features().x86();
    return features.hasAVX() && features.hasF16C();
}
