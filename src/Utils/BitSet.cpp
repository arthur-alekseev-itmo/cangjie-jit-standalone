#include "BitSet.h"

bool BitSet::Contains(LowValID value) const {
    const auto word = value / 64;
    return word < _elements.size() && (_elements[word] & (uint64_t{1} << (value % 64))) != 0;
}

void BitSet::Set(LowValID value, bool present) {
    const auto word = value / 64;
    if (word >= _elements.size()) {
        if (!present) {
            return;
        }
        _elements.resize(word + 1, 0);
    }
    const auto mask = uint64_t{1} << (value % 64);
    const bool wasPresent = (_elements[word] & mask) != 0;
    if (wasPresent == present) {
        return;
    }
    if (present) {
        _elements[word] |= mask;
        ++_elementCount;
    } else {
        _elements[word] &= ~mask;
        --_elementCount;
        while (!_elements.empty() && _elements.back() == 0) {
            _elements.pop_back();
        }
    }
}

std::vector<LowValID> BitSet::GetValues() const {
    std::vector<LowValID> values;
    values.reserve(_elementCount);
    for (size_t word = 0; word < _elements.size(); ++word) {
        auto bits = _elements[word];
        while (bits != 0) {
            const auto bit = static_cast<unsigned>(__builtin_ctzll(bits));
            values.push_back(word * 64 + bit);
            bits &= bits - 1;
        }
    }
    return values;
}

bool BitSet::UnionWith(const BitSet& other) {
    if (_elements.size() < other._elements.size()) {
        _elements.resize(other._elements.size(), 0);
    }
    bool changed = false;
    for (size_t i = 0; i < other._elements.size(); ++i) {
        const auto added = other._elements[i] & ~_elements[i];
        if (added != 0) {
            _elements[i] |= added;
            _elementCount += static_cast<size_t>(__builtin_popcountll(added));
            changed = true;
        }
    }
    return changed;
}

bool BitSet::operator==(const BitSet& other) const {
    return _elements == other._elements;
}
