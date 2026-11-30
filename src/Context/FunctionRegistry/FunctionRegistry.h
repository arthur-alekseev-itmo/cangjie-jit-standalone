#include "Context/FunctionRegistry/FunctionEntry.h"
#include "cangjie/CHIR/CHIR.h"
#include "cangjie/CHIR/IR/Value/Value.h"

#pragma once

using namespace Cangjie;

class FunctionRegistry {
public:
    /// Create empty function regisrty
    explicit FunctionRegistry();

    /// Get or create a function entry
    FunctionEntry* GetOrCreate(CHIR::Function* function);

private:
    std::unordered_map<CHIR::Function*, FunctionEntry*> _entries;
};
