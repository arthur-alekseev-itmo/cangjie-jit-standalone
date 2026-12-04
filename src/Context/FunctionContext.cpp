#include "FunctionContext.h"

#include "Context/GlobalContext.h"
#include "asmjit/core/codeholder.h"
#include "asmjit/x86/x86assembler.h"

CodegenContext::CodegenContext(GlobalContext* globalContext) : code(asmjit::CodeHolder()), assembler(asmjit::x86::Assembler()) {
    error = asmjit::kErrorOk;
    code.init(globalContext->asmjitRuntime.environment());
    error = code.attach(&assembler);
}

asmjit::Label LabelCollection::GetBlockLabel(asmjit::x86::Assembler& assembler, CHIR::Block* block) {
    auto found = blocks.find(block);
    if (found != blocks.end()) {
        return found->second;
    }

    auto label = assembler.newLabel();
    blocks.emplace(block, label);
    return label;
}
