#pragma once

#include "Context/FunctionContext.h"
#include "cangjie/CHIR/IR/Expression/Expression.h"
#include "cangjie/CHIR/IR/Value/Value.h"

using namespace Cangjie;

class CompileBlock final {
public:
    void Compile(FunctionContext* contenxt, CHIR::Block* block);

private:
    void CompileExpression(FunctionContext* context, CHIR::Expression* expression);
};
