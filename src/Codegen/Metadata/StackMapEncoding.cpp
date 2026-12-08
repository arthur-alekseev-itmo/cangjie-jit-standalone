#include "Codegen/Metadata/FunctionMetadata.h"
#include "Utils/BinaryUtils.h"

#include <algorithm>
#include <array>
#include <functional>
#include <map>

namespace JitMetadata::Detail {

inline unsigned BitWidth(uint32_t value)
{
    unsigned width = 0;
    for (; value != 0; value >>= 1) {
        ++width;
    }
    return width;
}

// Stack-map header integers 0..11 fit in one nibble. A nibble of 11 + N
// introduces an N-byte value in the following 8 * N bits, for N = 1..4.
inline void WriteStackMapUInt(BinaryUtils::Writer& out, uint32_t value)
{
    if (value <= 11) {
        out.WriteBits(value, 4);
        return;
    }
    const auto bytes = (BitWidth(value) + 7) / 8;
    out.WriteBits(11 + bytes, 4);
    out.WriteBits(value, bytes * 8);
}

inline uint32_t RegisterBit(GPRegisterType reg)
{
    // Indexed by GPRegisterType, values are runtime RegisterId numbers.
    constexpr std::array<unsigned, 16> ids{0, 3, 2, 1, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    return uint32_t{1} << ids.at(static_cast<unsigned>(reg));
}

struct RootBits {
    uint32_t registers = 0;
    std::vector<int32_t> slots;

    void Add(const FrameLocation& location)
    {
        if (const auto* reg = std::get_if<GPRegisterType>(&location)) {
            registers |= RegisterBit(*reg);
        } else {
            const auto offset = std::get<FrameSlot>(location).offset;
            if (offset % 8 != 0) {
                throw std::invalid_argument("unaligned stack-map slot");
            }
            slots.push_back(offset);
        }
    }
};

struct RootIndices {
    uint32_t reg = 0;
    uint32_t slot = 0;
};

struct StackMapRow {
    PcOffset pc;
    RootIndices heap;
    uint32_t line;
    uint32_t derived;
    RootIndices stack;
};

inline uint32_t NextIndex(size_t count)
{
    if (count >= UINT32_MAX) {
        throw std::length_error("Cangjie stack-map table index overflow");
    }
    return static_cast<uint32_t>(count + 1);
}

struct RootTables {
    std::vector<uint32_t> registers;
    std::vector<std::vector<int32_t>> slots;
    uint32_t maxRegisterMask = 0;
    uint32_t slotWidth = 0;
    unsigned slotBaseWidth = 8;

    RootIndices Add(RootBits& bits)
    {
        RootIndices indices;
        if (bits.registers != 0) {
            indices.reg = NextIndex(registers.size());
            registers.push_back(bits.registers);
            maxRegisterMask |= bits.registers;
        }
        if (!bits.slots.empty()) {
            indices.slot = NextIndex(slots.size());
            std::sort(bits.slots.begin(), bits.slots.end(), std::greater<int32_t>{});
            bits.slots.erase(std::unique(bits.slots.begin(), bits.slots.end()), bits.slots.end());
            const auto base = bits.slots.front();
            const auto baseWidth = base < INT16_MIN || base > INT16_MAX ? 32u :
                base < INT8_MIN || base > INT8_MAX ? 16u : 8u;
            slotBaseWidth = std::max(slotBaseWidth, baseWidth);
            slotWidth = std::max(slotWidth, SlotBit(base, bits.slots.back()) + 1);
            slots.push_back(std::move(bits.slots));
        }
        return indices;
    }

    static uint32_t SlotBit(int32_t base, int32_t offset)
    {
        return static_cast<uint32_t>((int64_t(base) - offset) / 8);
    }

    static void WriteZeros(BinaryUtils::Writer& out, uint32_t count)
    {
        while (count > 64) {
            out.WriteBits(0, 64);
            count -= 64;
        }
        out.WriteBits(0, count);
    }

    // Two root dictionaries: [register count, mask width, masks], then
    // [slot count, base width in bytes, bitmap width, (signed base, bitmap)...].
    // A slot bitmap's bit i denotes the frame offset base - 8*i.
    void Write(BinaryUtils::Writer& out) const
    {
        const auto regWidth = BitWidth(maxRegisterMask);
        WriteStackMapUInt(out, static_cast<uint32_t>(registers.size()));
        WriteStackMapUInt(out, regWidth);
        for (auto mask : registers) {
            out.WriteBits(mask, regWidth);
        }
        WriteStackMapUInt(out, static_cast<uint32_t>(slots.size()));
        WriteStackMapUInt(out, slotBaseWidth);
        WriteStackMapUInt(out, slotWidth);
        for (const auto& offsets : slots) {
            const auto base = offsets.front();
            const uint64_t baseMask = (uint64_t{1} << slotBaseWidth) - 1;
            out.WriteBits(static_cast<uint32_t>(base) & baseMask, slotBaseWidth);
            uint32_t position = 0;
            for (auto offset : offsets) {
                const auto bit = SlotBit(base, offset);
                WriteZeros(out, bit - position);
                out.WriteBits(1, 1);
                position = bit + 1;
            }
            WriteZeros(out, slotWidth - position);
        }
    }
};

inline int64_t LocationOrder(const FrameLocation& location)
{
    if (const auto* reg = std::get_if<GPRegisterType>(&location)) {
        return int64_t(INT32_MIN) - (1 << 16) + RegisterBit(*reg);
    }
    return -int64_t(std::get<FrameSlot>(location).offset);
}

inline RootIndices AddPointerLocations(RootTables& tables, const std::vector<FrameLocation>& locations)
{
    RootBits bits;
    for (const auto& location : locations) {
        bits.Add(location);
    }
    return tables.Add(bits);
}

inline uint32_t AddDerived(RootTables& tables, std::vector<RootIndices>& entries, const PointerMap& map)
{
    if (map.derived.empty()) {
        return 0;
    }
    // The reader consumes one pair per base: registers in increasing runtime
    // register ID, followed by slots in decreasing frame offset.
    std::map<int64_t, RootBits> byBase;
    for (const auto& root : map.roots) {
        byBase.try_emplace(LocationOrder(root));
    }
    for (const auto& derived : map.derived) {
        const auto base = byBase.find(LocationOrder(derived.base));
        if (base == byBase.end()) {
            throw std::invalid_argument("derived pointer base is not a mapped root");
        }
        if (LocationOrder(derived.base) != LocationOrder(derived.derived)) {
            base->second.Add(derived.derived);
        }
    }
    const auto start = NextIndex(entries.size());
    for (auto& entry : byBase) {
        NextIndex(entries.size());
        entries.push_back(tables.Add(entry.second));
    }
    return start;
}

// Stack-map prologue: frame size in bytes, slot format (0 = plain bitmap), then
// a callee-save mask ordered RBX, R12, R13, R14, R15. Each set bit has one spill
// distance in 8-byte units below the frame base, in mask order.
inline void WritePrologue(BinaryUtils::Writer& out, const StackMap& map)
{
    WriteStackMapUInt(out, map.frameSize);
    WriteStackMapUInt(out, 0); // Plain slot bitmap format.
    constexpr std::array calleeSaved{GPRegisterType::RBX, GPRegisterType::R12, GPRegisterType::R13,
        GPRegisterType::R14, GPRegisterType::R15};
    std::array<uint32_t, calleeSaved.size()> spills{};
    uint32_t mask = 0;
    for (const auto& saved : map.savedRegisters) {
        const auto reg = std::find(calleeSaved.begin(), calleeSaved.end(), saved.reg);
        if (reg == calleeSaved.end() || saved.spill.offset >= 0 || saved.spill.offset % 8 != 0) {
            throw std::invalid_argument("invalid Linux x86-64 callee-save location");
        }
        const auto index = static_cast<unsigned>(reg - calleeSaved.begin());
        const auto bit = 1u << index;
        if ((mask & bit) != 0) {
            throw std::invalid_argument("duplicate callee-save location");
        }
        mask |= bit;
        spills[index] = static_cast<uint32_t>(-int64_t(saved.spill.offset) / 8);
    }
    WriteStackMapUInt(out, mask);
    for (unsigned i = 0; i < spills.size(); ++i) {
        if ((mask & (1u << i)) != 0) {
            WriteStackMapUInt(out, spills[i]);
        }
    }
}

// After the prologue: row count, index widths in row order, and a padding-bit
// count followed by zeros. Each byte-aligned row contains a u32 resume PC,
// then packed indices for heap registers, heap slots, source line, derived roots,
// and (with stack growth) stack-pointer registers and slots. Indices are
// one-based (0 = absent); the last index includes any padding to the next byte.
// Following the rows are the root dictionaries, [line count, line width, lines],
// and [derived pair count, register/slot index pairs]. A derived index starts
// a run of one pair per heap root, in register-ID then descending slot order.
// Zero bits fill the final byte; four zero bytes allow the runtime's read-ahead.
// Bit fields are written low bits first.
void WriteStackMap(BinaryUtils::Writer& out, const StackMap& map, bool stackGrowth)
{
    const auto& safepoints = map.safepoints;
    RootTables roots;
    std::vector<StackMapRow> rows;
    std::vector<RootIndices> derived;
    std::vector<uint32_t> lines;
    uint32_t maxLine = 0;
    rows.reserve(safepoints.size());
    for (const auto& point : safepoints) {
        if ((!rows.empty() && point.resumePC <= rows.back().pc) || (!stackGrowth && !point.stackPointers.empty())) {
            throw std::invalid_argument("unordered safepoint or stack pointers with stack growth disabled");
        }
        auto heap = AddPointerLocations(roots, point.heap.roots);
        auto stack = AddPointerLocations(roots, point.stackPointers);
        auto derivedIndex = AddDerived(roots, derived, point.heap);
        uint32_t line = 0;
        if (point.sourceLine) {
            line = NextIndex(lines.size());
            lines.push_back(*point.sourceLine);
            maxLine = std::max(maxLine, *point.sourceLine);
        }
        NextIndex(rows.size());
        rows.push_back({point.resumePC, heap, line, derivedIndex, stack});
    }

    WritePrologue(out, map);
    WriteStackMapUInt(out, static_cast<uint32_t>(rows.size()));
    const auto regWidth = BitWidth(static_cast<uint32_t>(roots.registers.size()));
    const auto slotWidth = BitWidth(static_cast<uint32_t>(roots.slots.size()));
    const auto lineWidth = BitWidth(static_cast<uint32_t>(lines.size()));
    const auto derivedWidth = BitWidth(static_cast<uint32_t>(derived.size()));
    const auto rowBits = regWidth + slotWidth + lineWidth + derivedWidth +
        (stackGrowth ? regWidth + slotWidth : 0);
    const auto rowPadding = (8 - rowBits % 8) % 8;
    // The last index field absorbs padding so every PC starts on a byte boundary.
    const auto encodedDerivedWidth = derivedWidth + (stackGrowth ? 0 : rowPadding);
    const auto encodedStackSlotWidth = slotWidth + rowPadding;
    if (encodedDerivedWidth > 32 || (stackGrowth && encodedStackSlotWidth > 32)) {
        throw std::length_error("padded stack-map index exceeds runtime bit width");
    }
    WriteStackMapUInt(out, regWidth);
    WriteStackMapUInt(out, slotWidth);
    WriteStackMapUInt(out, lineWidth);
    WriteStackMapUInt(out, encodedDerivedWidth);
    if (stackGrowth) {
        WriteStackMapUInt(out, regWidth);
        WriteStackMapUInt(out, encodedStackSlotWidth);
    }
    // Header fields are nibble-based. Write the padding count as a nibble,
    // then zeros to align the first PC (the count itself also takes four bits).
    const auto headerPadding = out.PendingBits() == 0 ? 4u : 0u;
    WriteStackMapUInt(out, headerPadding);
    out.WriteBits(0, headerPadding);
    for (const auto& row : rows) {
        out.WriteLE(row.pc);
        out.WriteBits(row.heap.reg, regWidth);
        out.WriteBits(row.heap.slot, slotWidth);
        out.WriteBits(row.line, lineWidth);
        out.WriteBits(row.derived, encodedDerivedWidth);
        if (stackGrowth) {
            out.WriteBits(row.stack.reg, regWidth);
            out.WriteBits(row.stack.slot, encodedStackSlotWidth);
        }
    }
    roots.Write(out);
    WriteStackMapUInt(out, static_cast<uint32_t>(lines.size()));
    const auto lineBits = BitWidth(maxLine);
    WriteStackMapUInt(out, lineBits);
    for (auto line : lines) {
        out.WriteBits(line, lineBits);
    }
    WriteStackMapUInt(out, static_cast<uint32_t>(derived.size()));
    for (const auto& pair : derived) {
        out.WriteBits(pair.reg, regWidth);
        out.WriteBits(pair.slot, slotWidth);
    }
    out.FinishByte();
    // BitsManager reads a five-byte window even for short values at the end.
    out.WriteLE<uint32_t>(0);
}

} // namespace JitMetadata::Detail

namespace JitMetadata {

std::vector<uint8_t> StackMap::Serialize(bool stackGrowth) const
{
    std::vector<uint8_t> bytes;
    BinaryUtils::Writer out(bytes);
    Detail::WriteStackMap(out, *this, stackGrowth);
    return bytes;
}

} // namespace JitMetadata
