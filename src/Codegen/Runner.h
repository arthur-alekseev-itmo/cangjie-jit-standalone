#include "Config/JitConfig.h"
#include "Context/GlobalContext.h"
#include "cangjie/CHIR/IR/Package.h"
#include <vector>

#pragma once

using namespace Cangjie;

class Runner {
public:
    /// Create and confiure
    explicit Runner(JitConfig config);

    /// Find and run main
    int Run(std::vector<CHIR::Package*> packages);

private:
    GlobalContext _context;
    CHIR::Function* LocateEntrypoint(std::vector<CHIR::Package*> packages);
};
