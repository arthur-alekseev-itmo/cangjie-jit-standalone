#pragma once

#include "CangjieRuntimeBindings.h"
#include <memory>
#include <string>

class CangjieRuntime {
public:
    explicit CangjieRuntime(const std::string& location) noexcept;
    ~CangjieRuntime();

    CangjieRuntimeBindings* GetBindings();

private:
    std::unique_ptr<CangjieRuntimeBindings> bindings;
    void InitRuntime();
};
