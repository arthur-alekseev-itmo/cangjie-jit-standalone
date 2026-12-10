#include "CompileExit.h"

#include "Context/FunctionContext.h"

void CompileExit::Compile(FunctionContext* context) {
    context->codegen.assembler.jmp(context->labels.exit);
}
