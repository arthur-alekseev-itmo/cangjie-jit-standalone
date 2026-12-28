#include "Runner.h"
#include "Config/JitConfig.h"
#include "Context/GlobalContext.h"
#include "Context/FunctionRegistry/FunctionRegistry.h"
#include "Context/TypeRegistry/TypeRegistry.h"
#include "Types.h"
#include "cangjie/CHIR/IR/Package.h"
#include "cangjie/Utils/ProfileRecorder.h"
#include "Function/CompileFunction.h"
#include <cstdlib>
#include <iostream>

Runner::Runner(const JitConfig& config)
    : logger(std::clog, config.log),
      context{CangjieRuntime(config.runtimePath, config.stackGrowEnabled, config.log.runtimeLoggingEnabled),
          FunctionRegistry(),
          TypeRegistry(*config.builder), {}, asmjit::JitRuntime(), logger} {
}

int Runner::Run(const std::vector<CHIR::Package*>& packages) {
    return ExecuteMain(PrepareEntrypoint(packages));
}

CodeAddress Runner::PrepareEntrypoint(const std::vector<CHIR::Package*>& packages) {
    using Cangjie::Utils::ProfileRecorder;
    ProfileRecorder codegen("Main Stage", "CodeGen");
    const auto entry = LocateEntrypoint(packages);
    {
        ProfileRecorder publication("JIT", "ClassPublication");
        context.runtime.PublishClasses(packages, context);
    }
    ProfileRecorder entrypoint("JIT", "Entrypoint");
    return context.functions.Materialize(context, entry);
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

CHIR::Function* Runner::LocateEntrypoint(const std::vector<CHIR::Package*>& packages) {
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
