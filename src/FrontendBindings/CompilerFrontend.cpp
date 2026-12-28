#include "FrontendBindings/CompilerFrontend.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "cangjie/Basic/DiagnosticEngine.h"
#include "cangjie/Driver/Driver.h"
#include "cangjie/Driver/TempFileManager.h"
#include "cangjie/Frontend/CompilerInvocation.h"
#include "cangjie/FrontendTool/DefaultCompilerInstance.h"
#include "cangjie/FrontendTool/FrontendTool.h"
#include "cangjie/FrontendTool/IncrementalCompilerInstance.h"
#include "cangjie/Utils/ProfileRecorder.h"
#include "cangjie/Utils/Utils.h"

extern char** environ;

class CompilerFrontend::State {
public:
    Cangjie::SourceManager sourceManager;
    Cangjie::DiagnosticEngine diagnostics;
    Cangjie::CompilerInvocation invocation;
    std::unique_ptr<Cangjie::DefaultCompilerInstance> instance;
    std::unique_ptr<Cangjie::CHIR::CHIRBuilder> builder;
};

CompilerFrontend::CompilerFrontend() = default;
CompilerFrontend::~CompilerFrontend() = default;

using Env = std::unordered_map<std::string, std::string>;
using Args = std::vector<std::string>;

namespace {
struct CompilationCleanup {
    ~CompilationCleanup()
    {
        Cangjie::TempFileManager::Instance().DeleteTempFiles();
        Cangjie::RuntimeInit::GetInstance().CloseRuntime();
    }
};

Env TranslateEnv() {
    Env environment;
    for (char** entry = environ; entry && *entry; ++entry) {
        std::string value(*entry);
        auto separator = value.find('=');
        if (separator != std::string::npos) {
            environment.emplace(value.substr(0, separator), value.substr(separator + 1));
        }
    }
    return environment;
}

std::string GetExecutablePath(const Args& args, const Env& env){
    auto executablePath = Cangjie::Utils::GetApplicationPath(args[0], env);
    if (!executablePath) {
        std::cerr << "Cannot locate compiler executable.\n";
        return {};
    }
    return *executablePath;
}
}

std::vector<Cangjie::CHIR::Package*> CompilerFrontend::RunFrontend(const std::vector<std::string>& args) {
    using Cangjie::Utils::ProfileRecorder;
    if (std::find(args.begin(), args.end(), "--profile-compile-time") != args.end()) {
        ProfileRecorder::Enable(true, ProfileRecorder::Type::TIMER);
    }
    ProfileRecorder frontend("JIT", "Frontend");
    state.reset();

    const auto environment = TranslateEnv();
    const auto executablePath = GetExecutablePath(args, environment);
    auto newState = std::make_unique<State>();

    newState->diagnostics.SetSourceManager(&newState->sourceManager);
    Cangjie::Driver driver(args, newState->diagnostics, executablePath);
    driver.EnvironmentSetup(environment);

    if (!driver.ParseArgs()) {
        std::cerr << "Invalid compiler options.\n";
        return {};
    }

    if (driver.driverOptions->showUsage || driver.driverOptions->printVersionOnly) {
        driver.ExecuteCompilation();
        return {};
    }

    if (!Cangjie::TempFileManager::Instance().Init(*driver.driverOptions, false)) {
        return {};
    }

    CompilationCleanup cleanup;
    newState->invocation.globalOptions = *driver.driverOptions;
    newState->invocation.globalOptions.executablePath = executablePath;
    newState->invocation.globalOptions.environment = driver.driverOptions->environment;
    newState->diagnostics.SetErrorCountLimit(newState->invocation.globalOptions.errorCountLimit);
    newState->diagnostics.RegisterHandler(driver.driverOptions->diagFormat);

    using Options = Cangjie::GlobalOptions;
    const auto& options = newState->invocation.globalOptions;
    if (options.outputMode == Options::OutputMode::CHIR ||
        options.emitCHIRPhase == Options::CandidateEmitCHIRPhase::RAW) {
        throw std::invalid_argument("Standalone JIT requires canonical CHIR; RAW CHIR output is not supported");
    }

    if (Cangjie::NeedCreateIncrementalCompilerInstance(newState->invocation.globalOptions)) {
        newState->instance = std::make_unique<Cangjie::IncrementalCompilerInstance>(newState->invocation, newState->diagnostics);
    } else {
        newState->instance = std::make_unique<Cangjie::DefaultCompilerInstance>(newState->invocation, newState->diagnostics);
    }

    if (!newState->instance->Compile(Cangjie::CompileStage::CHIR)) {
        return {};
    }
    newState->builder = std::make_unique<Cangjie::CHIR::CHIRBuilder>(newState->instance->GetCHIRContext());

    const auto& packages = newState->instance->GetASTPkg2CHIRPkgMap();
    state = std::move(newState);

    auto result = std::vector<Cangjie::CHIR::Package*>();
    for (const auto& package : packages) {
        result.push_back(package.second);
    }
    return result;
}

Cangjie::CHIR::CHIRBuilder& CompilerFrontend::GetBuilder() {
    return *state->builder;
}
