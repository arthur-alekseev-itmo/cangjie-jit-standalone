#include "Runner.h"
#include "Config/JitConfig.h"
#include "Context/GlobalContext.h"
#include "Context/FunctionRegistry/FunctionRegistry.h"
#include "Context/TypeRegistry/TypeRegistry.h"
#include "Types.h"
#include "cangjie/CHIR/IR/Package.h"
#include "Function/CompileFunction.h"
#include <cstdlib>
#include <iostream>

Runner::Runner(const JitConfig& config)
    : logger(std::clog, config.log),
      context{CangjieRuntime(config.runtimePath, config.stackGrowEnabled, config.log.runtimeLoggingEnabled),
          FunctionRegistry(),
          TypeRegistry(*config.builder), {}, asmjit::JitRuntime(), logger} {
}

int Runner::Run(std::vector<CHIR::Package*> packages) {
    const auto entry = LocateEntrypoint(packages);
    context.runtime.PublishClasses(packages, context.types);
    const auto entryAddress = context.functions.Materialize(context, entry);
    return ExecuteMain(entryAddress);
}

int Runner::ExecuteMain(CodeAddress address) {
    auto bindings = context.runtime.GetBindings();
    const auto entry = reinterpret_cast<CJTaskFunc>(address);
    const auto handle = bindings->GetRunTask()(entry, nullptr);
    if (!handle) {
        std::cerr << "Error running task" << std::endl;
        std::exit(1);
    }

    void* value = nullptr;
    const int status = bindings->GetTaskReturn()(handle, &value);
    bindings->GetReleaseTask()(handle);
    if (status != E_OK) {
        std::cerr << "JIT: GetTaskRet failed with error " + std::to_string(status) << std::endl;
        std::exit(1);
    }

    int mainResult;
    std::memcpy(&mainResult, &value, sizeof(mainResult));
    return mainResult;
}

CHIR::Function* Runner::LocateEntrypoint(std::vector<CHIR::Package*> packages) {
    for (auto& package : packages) {
        for (auto& fun : package->GetGlobalFunctions()) {
            if (fun->GetIdentifierWithoutPrefix() == USER_MAIN_MANGLED_NAME) {
                return fun;
            }
        }
    }

    std::cerr << "Unable to find main function" << std::endl;
    std::exit(1);
}
