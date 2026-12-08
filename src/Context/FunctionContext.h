#pragma once

#include <unordered_map>
#include <vector>
#include "Codegen/Metadata/FunctionMetadata.h"
#include "Machine/ArgPlacement.h"
#include "Machine/Lowering/Lowering.h"
#include "Machine/ValuePlacement.h"
#include "Context/GlobalContext.h"
#include "asmjit/core/codeholder.h"
#include "asmjit/core/globals.h"
#include "asmjit/core/operand.h"
#include "asmjit/x86/x86assembler.h"
#include "cangjie/CHIR/IR/Value/Value.h"

class Liveness;

struct CodegenContext {
    asmjit::CodeHolder code;
    asmjit::x86::Assembler assembler;
    asmjit::Error error;

    explicit CodegenContext(GlobalContext* context);
};

struct LabelCollection {
    std::vector<asmjit::Label> blocks;
    asmjit::Label entry;
    asmjit::Label exit;
};

struct ExceptionCallSite {
    size_t begin;
    size_t end;
    const CHIR::Block* handler;
};

struct FunctionContext {
    CHIR::Function* function;
    GlobalContext* global;
    CodegenContext codegen;
    LabelCollection labels;
    const LoweredSignature& signature;
    ArgPlacement argumentLocations;
    ValuePlacement placement;
    JitMetadata::FunctionMetadata metadata{};
    const ValueNumeration* numeration = nullptr;
    Liveness* liveness = nullptr;
    std::vector<ExceptionCallSite> exceptionCalls;
    std::unordered_map<const CHIR::Block*, size_t> landingPads;
};
