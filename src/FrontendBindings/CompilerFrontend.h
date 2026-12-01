#pragma once

#include <memory>
#include <vector>
#include <cangjie/CHIR/CHIR.h>

class CompilerFrontend {
public:
    CompilerFrontend();
    ~CompilerFrontend();
    CompilerFrontend(const CompilerFrontend&) = delete;
    CompilerFrontend& operator=(const CompilerFrontend&) = delete;

    std::vector<Cangjie::CHIR::Package*> RunFrontend(int argc, char** argv);
    Cangjie::CHIR::CHIRBuilder& GetBuilder();

private:
    class State;
    std::unique_ptr<State> state;
};
