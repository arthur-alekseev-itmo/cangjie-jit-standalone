#include "FrontendBindings/CompilerFrontend.h"
#include <iostream>

int main(int argc, char** argv) {
    const auto packages = CompilerFrontend().RunFrontend(argc, argv);
    std::cout << "Got " << packages.size() << " CHIR packages" << std::endl;
    return 0;
}
