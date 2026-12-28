#include "FunctionRegistry.h"

#include "Codegen/Function/CompileFunction.h"
#include "Codegen/Function/CompileFunctionStub.h"
#include "Context/GlobalContext.h"
#include "JitAssert.h"
#include "cangjie/Utils/ProfileRecorder.h"

FunctionEntry& FunctionRegistry::GetOrCreate(Cangjie::CHIR::Function* function) {
    return entries.try_emplace(function, function).first->second;
}

CodeAddress FunctionRegistry::Compile(GlobalContext& context, FunctionEntry& entry) {
    if (entry.target) {
        return entry.target;
    }
    const auto target = CompileFunction().Compile(&context, entry.function);
    JIT_CHECKED(target != 0);
    entry.target = target;
    return target;
}

CodeAddress FunctionRegistry::Materialize(GlobalContext& context, Cangjie::CHIR::Function* function) {
    return Compile(context, GetOrCreate(function));
}

CodeAddress FunctionRegistry::Resolve(GlobalContext& context, FunctionEntry& entry) {
    Cangjie::Utils::ProfileRecorder codegen("Main Stage", "CodeGen");
    Cangjie::Utils::ProfileRecorder lazy("JIT", "LazyCompilation");
    return Compile(context, entry);
}

CodeAddress FunctionRegistry::Request(GlobalContext& context, Cangjie::CHIR::Function* function) {
    auto& entry = GetOrCreate(function);
    if (entry.target) {
        return entry.target;
    }
    if (!entry.stub) {
        entry.stub = CompileFunctionStub::Compile(context, entry);
    }
    return entry.stub;
}
