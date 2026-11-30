#include "Runner.h"
#include "Config/JitConfig.h"
#include "Context/GlobalContext.h"

Runner::Runner(JitConfig config) : _context(GlobalContext(config)) {}
