#include "Codegen/Metadata/FunctionMetadata.h"
#include "Utils/BinaryUtils.h"

#include <array>

namespace JitMetadata::Detail {

void WriteStackMap(BinaryUtils::Writer& out, const StackMap& map, bool stackGrowth);

static uintptr_t ResolveTypeAddress(const TypeRef& type, const std::vector<uintptr_t>& localAddresses)
{
    const auto* runtime = std::get_if<RuntimeTypeAddress>(&type);
    const auto address = runtime ? runtime->address : localAddresses.at(std::get<LocalTypeIndex>(type).index);
    if (address == 0) {
        throw std::invalid_argument("unresolved native TypeInfo address");
    }
    return address;
}

static size_t ULEBWidth(uint64_t value)
{
    size_t width = 1;
    while (value >= 0x80) {
        value >>= 7;
        ++width;
    }
    return width;
}

static void WriteTraceInfo(BinaryUtils::Writer& out, const std::optional<TraceInfo>& trace)
{
    constexpr std::array<size_t, 3> stringFields{8, 12, 16};
    constexpr size_t dictionaryField = 20;
    // The string fields and dictionary offset are unsigned, descriptor-relative.
    const std::array<std::string_view, 3> strings = trace ?
        std::array<std::string_view, 3>{trace->method, trace->directory, trace->file} :
        std::array<std::string_view, 3>{};
    std::string dictionary;
    uint8_t entries = 0;
    for (size_t i = 0; i < strings.size(); ++i) {
        out.PatchLE(stringFields[i], static_cast<uint32_t>(out.Offset()));
        if (!strings[i].empty()) {
            if (strings[i].find_first_of(std::string_view(",\0", 2)) != std::string_view::npos ||
                strings[i].size() > INT32_MAX - out.Offset() - 32) {
                throw std::invalid_argument("trace string is not representable in the native dictionary");
            }
            dictionary.append(strings[i]);
            dictionary.push_back(',');
            out.WriteULEB128(++entries);
        }
        out.WriteLE<uint8_t>(0);
    }
    // Keep the dictionary count word aligned, with the format byte just before it.
    out.WriteLE<uint8_t>(0);
    out.Align(4);
    out.PatchLE(out.Offset() - 1, uint8_t{1}); // Default stack trace format.
    out.PatchLE(dictionaryField, static_cast<uint32_t>(out.Offset()));
    out.WriteLE<uint32_t>(entries);
    if (entries) {
        out.WriteLE<uint32_t>(8); // One subdictionary, immediately after the offset.
        out.WriteCString(dictionary);
    }
}

} // namespace JitMetadata::Detail

namespace JitMetadata {

std::vector<uint8_t> ExceptionTable::Serialize(const std::vector<uintptr_t>& localTypeAddresses) const
{
    if (catchTypes.size() > UINT8_MAX) {
        throw std::invalid_argument("too many native exception selectors");
    }
    std::vector<uint8_t> callSites;
    std::vector<uint8_t> actions;
    BinaryUtils::Writer sitesOut(callSites);
    BinaryUtils::Writer actionsOut(actions);
    PcOffset previousEnd = 0;
    for (const auto& range : ranges) {
        if (range.begin < previousEnd || range.begin >= range.end ||
            (range.landingPad && *range.landingPad == 0) || (!range.landingPad && !range.catches.empty())) {
            throw std::invalid_argument("invalid native exception range");
        }
        previousEnd = range.end;
        size_t action = 0;
        // Reverse the chain so a nonterminal action can reach the preceding
        // two-byte record with a one-byte signed delta from the end of itself.
        for (auto it = range.catches.rbegin(); it != range.catches.rend(); ++it) {
            if (it->selector == 0 || it->selector > catchTypes.size()) {
                throw std::invalid_argument("invalid native exception selector");
            }
            const auto next = actionsOut.Offset() + 1;
            actionsOut.WriteLE(it->selector);
            actionsOut.WriteLE<uint8_t>(action == 0 ? 0 : 0x7c); // SLEB128 -4.
            action = next;
        }
        sitesOut.WriteULEB128(range.begin);
        sitesOut.WriteULEB128(range.end - range.begin);
        sitesOut.WriteULEB128(range.landingPad.value_or(0));
        sitesOut.WriteULEB128(action);
    }

    constexpr size_t typeWidth = 8; // Linux x86-64 absolute type pointers.
    const size_t bodySize = 1 + Detail::ULEBWidth(callSites.size()) + callSites.size() + actions.size();
    const size_t unpaddedOffset = bodySize + typeWidth * catchTypes.size();
    size_t typeEndOffset = unpaddedOffset;
    while ((2 + Detail::ULEBWidth(typeEndOffset) + typeEndOffset) % typeWidth != 0) {
        ++typeEndOffset;
    }
    std::vector<uint8_t> bytes;
    BinaryUtils::Writer out(bytes);
    out.WriteLE<uint8_t>(0xff); // Omitted landing-pad base; use function entry.
    out.WriteLE<uint8_t>(0); // Absolute type pointers.
    out.WriteULEB128(typeEndOffset);
    out.WriteLE<uint8_t>(1); // ULEB128 callsite fields.
    out.WriteULEB128(callSites.size());
    out.Append(callSites);
    out.Append(actions);
    for (size_t i = unpaddedOffset; i < typeEndOffset; ++i) {
        out.WriteLE<uint8_t>(0);
    }
    for (auto it = catchTypes.rbegin(); it != catchTypes.rend(); ++it) {
        out.WriteLE<uint64_t>(*it ? Detail::ResolveTypeAddress(**it, localTypeAddresses) : 0);
    }
    return bytes;
}

std::vector<uint8_t> FunctionMetadata::Serialize(bool stackGrowth,
    const std::vector<uintptr_t>& localTypeAddresses) const
{
    for (const auto& point : stackMap.safepoints) {
        if (point.resumePC > codeSize) {
            throw std::invalid_argument("safepoint is outside the function");
        }
    }
    constexpr size_t stackMapField = 0;
    constexpr size_t exceptionField = 24;
    std::vector<uint8_t> bytes;
    BinaryUtils::Writer out(bytes);
    out.WriteLE<int32_t>(0); // Field-relative stack map reference, patched below.
    out.WriteLE(codeSize);
    for (unsigned i = 0; i < 5; ++i) {
        out.WriteLE<uint32_t>(0); // Trace fields and field-relative EH reference.
    }
    Detail::WriteTraceInfo(out, trace);
    out.Align(4);
    out.PatchLE(stackMapField, BinaryUtils::Relative32(stackMapField, out.Offset()));
    Detail::WriteStackMap(out, stackMap, stackGrowth);
    if (exceptions) {
        for (const auto& range : exceptions->ranges) {
            if (range.end > codeSize || (range.landingPad && *range.landingPad >= codeSize)) {
                throw std::invalid_argument("exception range or landing pad is outside the function");
            }
        }
        out.Align(8);
        out.PatchLE(exceptionField, BinaryUtils::Relative32(exceptionField, out.Offset()));
        out.Append(exceptions->Serialize(localTypeAddresses));
    }
    return bytes;
}

int32_t FunctionMetadata::DescriptorLink(uintptr_t descriptorAddress) const
{
    if (entry < 4 || descriptorAddress == 0) {
        throw std::invalid_argument("missing managed entry or descriptor address");
    }
    return BinaryUtils::Relative32(entry - 4, descriptorAddress);
}

} // namespace JitMetadata
