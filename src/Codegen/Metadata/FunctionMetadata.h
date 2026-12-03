#pragma once

#include "Codegen/Metadata/References.h"
#include "Machine/Location.h"
#include "Types.h"

#include <optional>
#include <string>
#include <vector>

namespace JitMetadata {

using PcOffset = uint32_t;

struct FrameSlot {
    // Signed byte displacement from the managed frame base.
    int32_t offset;
};

using FrameLocation = std::variant<GPRegisterType, FrameSlot>;

struct SavedRegister {
    GPRegisterType reg;
    FrameSlot spill;
};

struct DerivedPointer {
    FrameLocation base;
    FrameLocation derived;
};

struct PointerMap {
    std::vector<FrameLocation> roots;
    std::vector<DerivedPointer> derived;
};

struct Safepoint {
    // Exact PC observed by the stack walker.
    PcOffset resumePC;
    PointerMap heap;
    // Independent pointers into the thread stack.
    std::vector<FrameLocation> stackPointers;
    std::optional<uint32_t> sourceLine;
};

struct StackMap {
    uint32_t frameSize;
    std::vector<SavedRegister> savedRegisters;
    std::vector<Safepoint> safepoints;

    [[nodiscard]] std::vector<uint8_t> Serialize(bool stackGrowth) const;
};

struct CatchAction {
    // One-based index into ExceptionTable::catchTypes.
    uint8_t selector;
};

struct ExceptionRange {
    PcOffset begin;
    PcOffset end;
    std::optional<PcOffset> landingPad;
    std::vector<CatchAction> catches;
};

struct ExceptionTable {
    std::vector<std::optional<TypeRef>> catchTypes;
    std::vector<ExceptionRange> ranges;

    [[nodiscard]] std::vector<uint8_t> Serialize(const std::vector<uintptr_t>& localTypeAddresses) const;
};

struct TraceInfo {
    std::string method;
    std::string directory;
    std::string file;
};

struct FunctionMetadata {
    CodeAddress entry;
    uint32_t codeSize;
    StackMap stackMap;
    std::optional<ExceptionTable> exceptions;
    std::optional<TraceInfo> trace;

    [[nodiscard]] std::vector<uint8_t> Serialize(
        bool stackGrowth,
        const std::vector<uintptr_t>& localTypeAddresses
    ) const;
    [[nodiscard]] int32_t DescriptorLink(uintptr_t descriptorAddress) const;
};

} // namespace JitMetadata

