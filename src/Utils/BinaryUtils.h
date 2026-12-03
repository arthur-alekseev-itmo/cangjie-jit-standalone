#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <vector>

namespace BinaryUtils {

// A zero displacement is reserved for null Cangjie DataRefOffset32 values.
inline int32_t Relative32(uintptr_t field, uintptr_t target)
{
    if (target == 0) {
        return 0;
    }
    constexpr auto maxPositive = static_cast<uintptr_t>(std::numeric_limits<int32_t>::max());
    const auto distance = target >= field ? target - field : field - target;
    if (distance == 0 || distance > maxPositive + (target < field)) {
        throw std::out_of_range("Cangjie relative reference does not fit in a nonzero i32");
    }
    return static_cast<int32_t>(target > field ? int64_t(distance) : -int64_t(distance));
}

class Writer {
public:
    explicit Writer(std::vector<uint8_t>& bytes) : bytes_(bytes) {}

    size_t Offset() const { return bytes_.size(); }
    unsigned PendingBits() const { return usedBits_; }

    template <typename T>
    void WriteLE(T value)
    {
        static_assert(std::is_integral_v<T> && !std::is_same_v<T, bool>);
        RequireByteAlignment();
        auto bits = static_cast<std::make_unsigned_t<T>>(value);
        for (size_t i = 0; i < sizeof(T); ++i) {
            bytes_.push_back(static_cast<uint8_t>(bits >> (i * 8)));
        }
    }

    template <typename T>
    void PatchLE(size_t offset, T value)
    {
        static_assert(std::is_integral_v<T> && !std::is_same_v<T, bool>);
        RequireByteAlignment();
        if (offset > Offset() || sizeof(T) > Offset() - offset) {
            throw std::out_of_range("binary patch is outside the buffer");
        }
        const auto bits = static_cast<std::make_unsigned_t<T>>(value);
        for (size_t i = 0; i < sizeof(T); ++i) {
            bytes_[offset + i] = static_cast<uint8_t>(bits >> (i * 8));
        }
    }

    void Append(const std::vector<uint8_t>& bytes)
    {
        RequireByteAlignment();
        bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
    }

    void WriteCString(std::string_view value)
    {
        RequireByteAlignment();
        if (value.find('\0') != std::string_view::npos) {
            throw std::invalid_argument("embedded NUL in metadata string");
        }
        bytes_.insert(bytes_.end(), value.begin(), value.end());
        bytes_.push_back(0);
    }

    void Align(size_t alignment)
    {
        RequireByteAlignment();
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            throw std::invalid_argument("binary alignment must be a power of two");
        }
        const auto padding = (size_t{0} - Offset()) & (alignment - 1);
        if (padding > bytes_.max_size() - Offset()) {
            throw std::length_error("binary alignment exceeds buffer capacity");
        }
        bytes_.resize(Offset() + padding, 0);
    }

    // Write low bits first, as required by Cangjie's stack map reader.
    void WriteBits(uint64_t value, unsigned width)
    {
        if (width > 64 || (width < 64 && (value >> width) != 0)) {
            throw std::out_of_range("value does not fit in binary bit field");
        }
        while (width != 0) {
            if (usedBits_ == 0) {
                bytes_.push_back(0);
            }
            const unsigned available = 8 - usedBits_;
            const unsigned count = width < available ? width : available;
            const auto mask = (1u << count) - 1;
            bytes_.back() |= static_cast<uint8_t>((value & mask) << usedBits_);
            usedBits_ = (usedBits_ + count) % 8;
            value >>= count;
            width -= count;
        }
    }

    void FinishByte() { usedBits_ = 0; } // Unwritten high bits are already zero.

    void WriteULEB128(uint64_t value)
    {
        RequireByteAlignment();
        while (value >= 0x80) {
            bytes_.push_back(static_cast<uint8_t>(value | 0x80));
            value >>= 7;
        }
        bytes_.push_back(static_cast<uint8_t>(value));
    }

private:
    void RequireByteAlignment() const
    {
        if (usedBits_ != 0) {
            throw std::logic_error("byte write in the middle of a binary bit field");
        }
    }

    std::vector<uint8_t>& bytes_;
    unsigned usedBits_ = 0;
};

} // namespace BinaryUtils
