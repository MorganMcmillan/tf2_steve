// Port of net.minecraft.util.BitArray (1.14.4): fixed-width integers packed
// into 64-bit words. In 1.14 an entry may straddle two words.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace steve {

class BitArray {
public:
    BitArray(int bits, int size);
    // `data` must hold exactly wordsFor(bits, size) words (asserted; callers validate network input).
    BitArray(int bits, int size, std::vector<uint64_t> data);

    int getAndSet(int index, int value);
    void set(int index, int value);
    int get(int index) const;

    const std::vector<uint64_t>& raw() const { return data_; }
    int size() const { return size_; }
    int bits() const { return bits_; }

    static size_t wordsFor(int bits, int size) { return (static_cast<size_t>(bits) * size + 63) / 64; }

private:
    std::vector<uint64_t> data_;
    int bits_;
    uint64_t mask_;
    int size_;
};

}  // namespace steve
