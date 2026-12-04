#pragma once

#include <memory>
#include <string>
#include <vector>
#include <cangjie/CHIR/CHIR.h>

class CompilerFrontend {
public:
    CompilerFrontend();
    ~CompilerFrontend();
    CompilerFrontend(const CompilerFrontend&) = delete;
    CompilerFrontend& operator=(const CompilerFrontend&) = delete;

    std::vector<Cangjie::CHIR::Package*> RunFrontend(const std::vector<std::string>& args);
    Cangjie::CHIR::CHIRBuilder& GetBuilder();

private:
    class State;
    std::unique_ptr<State> state;
};
