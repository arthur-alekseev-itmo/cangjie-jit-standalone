#pragma once

#include "Context/FunctionRegistry/FunctionEntry.h"

#include <unordered_map>

struct GlobalContext;

class FunctionRegistry {
public:
    CodeAddress Materialize(GlobalContext& context, Cangjie::CHIR::Function* function);
    CodeAddress Resolve(GlobalContext& context, FunctionEntry& entry);
    // Compilation and lazy resolution run on a single thread.
    CodeAddress Request(GlobalContext& context, Cangjie::CHIR::Function* function);

private:
    FunctionEntry& GetOrCreate(Cangjie::CHIR::Function* function);
    CodeAddress Compile(GlobalContext& context, FunctionEntry& entry);

    std::unordered_map<Cangjie::CHIR::Function*, FunctionEntry> entries;
};
