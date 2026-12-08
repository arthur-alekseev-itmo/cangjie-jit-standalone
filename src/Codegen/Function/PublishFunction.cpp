#include "PublishFunction.h"

#include "Context/FunctionContext.h"
#include "JitAssert.h"
#include "Utils/BinaryUtils.h"

CodeAddress PublishFunction::Publish(
    GlobalContext& global, CodegenContext& codegen, JitMetadata::FunctionMetadata& metadata) {
    auto& assembler = codegen.assembler;
    metadata.codeSize = static_cast<uint32_t>(BinaryUtils::Relative32(PREFIX_SIZE, assembler.offset()));

    assembler.align(asmjit::AlignMode::kData, metadata.exceptions ? alignof(uint64_t) : PREFIX_SIZE);
    const auto link = BinaryUtils::Relative32(0, assembler.offset());
    const auto descriptor = metadata.Serialize(global.runtime.IsStackGrowthEnabled(), {});
    assembler.embed(descriptor.data(), descriptor.size());

    const auto image_end = assembler.offset();
    assembler.setOffset(0);
    assembler.embedUInt32(static_cast<uint32_t>(link));
    assembler.setOffset(image_end);

    void* base = nullptr;
    JIT_CHECKED(global.asmjitRuntime.add(&base, &codegen.code) == asmjit::kErrorOk);
    metadata.entry = reinterpret_cast<CodeAddress>(base) + PREFIX_SIZE;
    return metadata.entry;
}
