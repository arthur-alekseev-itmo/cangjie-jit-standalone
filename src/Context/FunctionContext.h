#pragma once

#include "Context/GlobalContext.h"
#include "asmjit/core/codeholder.h"
#include "asmjit/core/globals.h"
#include "asmjit/x86/x86assembler.h"

struct CodegenContext {
    asmjit::CodeHolder code;
    asmjit::x86::Assembler assembler;
    asmjit::Error error;

    explicit CodegenContext(GlobalContext* context);
};

struct LabelCollection {
    asmjit::Label entry;
    asmjit::Label exit;
};

struct FunctionContext {
    CHIR::Function* function;
    GlobalContext* global;
    CodegenContext codegen;
    LabelCollection labels;
};
