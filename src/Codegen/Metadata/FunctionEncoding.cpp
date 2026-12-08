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

// TraceInfo uses four u32 offsets in the function descriptor: method, directory,
// file, and dictionary, all relative to the descriptor start. Each string field
// points at a zero byte; nonempty strings are supplied by the dictionary instead.
// The 4-byte-aligned dictionary has a format byte (1) immediately before it, then
// a u32 entry count. If nonempty, a u32 offset (8) points to a NUL-terminated
// sequence of entries: string bytes, comma, one-based ULEB128 index assigned
// in method/directory/file order, skipping empty strings.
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

// Native LSDA: u8 landing-pad base encoding (0xff = function entry), u8 type
// encoding (0 = absolute pointers), ULEB128 type-table end offset measured from
// after that field, u8 call-site encoding (1 = ULEB128), then ULEB128 call-site
// byte length. Each call site is [start, length, landing pad, action], as ULEB128;
// code offsets are entry-relative, and zero means no landing pad/action.
// Nonzero actions are one-based byte offsets into the following action table.
// Each action holds a u8 type selector and an SLEB128 next delta (0 or 1 here,
// relative to the delta field). After alignment padding come u64 TypeInfo
// pointers in reverse selector order: selector 1 is last, null is catch-all.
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
        const auto action = range.catches.empty() ? 0 : actionsOut.Offset() + 1;
        // The native runtime measures the SLEB128 delta from its first byte,
        // not from the end of the field. The next selector is one byte ahead.
        for (size_t i = 0; i < range.catches.size(); ++i) {
            const auto selector = range.catches[i].selector;
            if (selector == 0 || selector > catchTypes.size()) {
                throw std::invalid_argument("invalid native exception selector");
            }
            actionsOut.WriteLE(selector);
            actionsOut.WriteLE<uint8_t>(i + 1 == range.catches.size() ? 0 : 1);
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

// The 28-byte little-endian function descriptor header is: at +0, stack-map
// rel32; +4, u32 code size; +8/+12/+16/+20, TraceInfo offsets; +24, exception
// table rel32 (zero if absent). Both rel32 values are relative to their fields.
// The payload is trace data, the stack map aligned to 4, then the optional
// exception table aligned to 8. The incoming descriptor link lives at entry - 4.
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
    out.WriteLE<int32_t>(0);
    out.WriteLE(codeSize);
    for (unsigned i = 0; i < 5; ++i) {
        out.WriteLE<uint32_t>(0); 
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
