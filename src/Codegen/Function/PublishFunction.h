#pragma once

#include "Types.h"

struct CodegenContext;
struct GlobalContext;
namespace JitMetadata {
struct FunctionMetadata;
}

class PublishFunction final {
public:
    static constexpr uint32_t PREFIX_SIZE = sizeof(uint32_t);

    // The assembler must start with a reserved descriptor-link word.
    static CodeAddress Publish(GlobalContext& global, CodegenContext& codegen, JitMetadata::FunctionMetadata& metadata);
};
