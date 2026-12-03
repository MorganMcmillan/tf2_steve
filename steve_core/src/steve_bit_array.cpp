#include "steve/bit_array.h"

#include <cassert>
#include <utility>

namespace steve {

BitArray::BitArray(int bits, int size) : BitArray(bits, size, std::vector<uint64_t>(wordsFor(bits, size))) {}

BitArray::BitArray(int bits, int size, std::vector<uint64_t> data)
    : data_(std::move(data)), bits_(bits), mask_((uint64_t{1} << bits) - 1), size_(size) {
    assert(bits >= 1 && bits <= 32);
    assert(data_.size() == wordsFor(bits, size));
}

// Java's >>> on long is a logical shift, which uint64_t >> already is.

int BitArray::getAndSet(int index, int value) {
    assert(index >= 0 && index < size_);
    assert(static_cast<uint64_t>(value) <= mask_);
    const int bitIndex = index * bits_;
    const int start = bitIndex >> 6;
    const int end = ((index + 1) * bits_ - 1) >> 6;
    const int shift = bitIndex ^ (start << 6);
    const uint64_t v = static_cast<uint64_t>(value) & mask_;
    int old = static_cast<int>((data_[start] >> shift) & mask_);
    data_[start] = (data_[start] & ~(mask_ << shift)) | (v << shift);
    if (start != end) {
        const int lowBits = 64 - shift;
        const int highBits = bits_ - lowBits;
        old |= static_cast<int>((data_[end] << lowBits) & mask_);
        data_[end] = ((data_[end] >> highBits) << highBits) | (v >> lowBits);
    }
    return old;
}

void BitArray::set(int index, int value) { getAndSet(index, value); }

int BitArray::get(int index) const {
    assert(index >= 0 && index < size_);
    const int bitIndex = index * bits_;
    const int start = bitIndex >> 6;
    const int end = ((index + 1) * bits_ - 1) >> 6;
    const int shift = bitIndex ^ (start << 6);
    if (start == end) return static_cast<int>((data_[start] >> shift) & mask_);
    const int lowBits = 64 - shift;
    return static_cast<int>(((data_[start] >> shift) | (data_[end] << lowBits)) & mask_);
}

}  // namespace steve
