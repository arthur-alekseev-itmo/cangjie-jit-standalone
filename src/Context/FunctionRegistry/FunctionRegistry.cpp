#include "FunctionRegistry.h"
#include "cangjie/CHIR/IR/Value/Value.h"

FunctionRegistry::FunctionRegistry() : _entries({}) {}

FunctionEntry* FunctionRegistry::GetOrCreate(CHIR::Function* function) {
    // TODO: Find function in _entries and if not found create new and return
    return nullptr;
}
