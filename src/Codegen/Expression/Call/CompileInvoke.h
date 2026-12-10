#include "CompileApply.h"

struct FunctionContext;
struct LoweredInstruction;

class CompileInvoke final {
public:
    static void Compile(FunctionContext* context, LoweredInstruction& instruction);
};
