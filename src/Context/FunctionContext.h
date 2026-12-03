#pragma once

#include "Codegen/Metadata/FunctionMetadata.h"
#include "Machine/Lowering.h"
#include "Machine/ValuePlacement.h"
#include "Context/GlobalContext.h"
#include "asmjit/core/codeholder.h"
#include "asmjit/core/globals.h"
#include "asmjit/x86/x86assembler.h"

class Liveness;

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
    LoweredSignature signature;
    std::optional<ValuePlacement> placement;
    JitMetadata::FunctionMetadata metadata{};
    // Borrowed from CompileFunction::Compile for the duration of code emission.
    const ValueNumeration* numeration = nullptr;
    Liveness* liveness = nullptr;
};
