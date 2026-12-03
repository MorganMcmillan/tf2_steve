// Port of java.util.Random (the 48-bit LCG Minecraft uses everywhere), so
// ported code that draws random numbers keeps Minecraft's distributions and
// call order. Same seed -> same sequence as Java.
#pragma once

#include <cmath>
#include <cstdint>

namespace steve {

class JavaRandom {
public:
    explicit JavaRandom(int64_t seed = 0) { setSeed(seed); }

    void setSeed(int64_t seed) {
        seed_ = (static_cast<uint64_t>(seed) ^ kMultiplier) & kMask;
        haveNextNextGaussian_ = false;
    }

    int32_t nextInt() { return next(32); }

    // Java: bound must be positive.
    int32_t nextInt(int32_t bound) {
        if (bound <= 0) return 0;
        if ((bound & -bound) == bound) {  // power of two
            return static_cast<int32_t>((static_cast<int64_t>(bound) * next(31)) >> 31);
        }
        int32_t bits, val;
        do {
            bits = next(31);
            val = bits % bound;
            // Java: while (bits - val + (bound - 1) < 0) using int overflow.
        } while (static_cast<int64_t>(bits) - val + (bound - 1) > INT32_MAX);
        return val;
    }

    int64_t nextLong() {
        const int64_t hi = static_cast<int64_t>(next(32));
        return static_cast<int64_t>(static_cast<uint64_t>(hi) << 32) + next(32);
    }

    bool nextBoolean() { return next(1) != 0; }
    float nextFloat() { return next(24) / static_cast<float>(1 << 24); }
    double nextDouble() {
        return static_cast<double>((static_cast<int64_t>(next(26)) << 27) + next(27)) * (1.0 / (int64_t{1} << 53));
    }

    double nextGaussian() {
        if (haveNextNextGaussian_) {
            haveNextNextGaussian_ = false;
            return nextNextGaussian_;
        }
        double v1, v2, s;
        do {
            v1 = 2 * nextDouble() - 1;
            v2 = 2 * nextDouble() - 1;
            s = v1 * v1 + v2 * v2;
        } while (s >= 1 || s == 0);
        const double multiplier = std::sqrt(-2 * std::log(s) / s);
        nextNextGaussian_ = v2 * multiplier;
        haveNextNextGaussian_ = true;
        return v1 * multiplier;
    }

private:
    static constexpr uint64_t kMultiplier = 0x5DEECE66DULL;
    static constexpr uint64_t kAddend = 0xBULL;
    static constexpr uint64_t kMask = (uint64_t{1} << 48) - 1;

    int32_t next(int bits) {
        seed_ = (seed_ * kMultiplier + kAddend) & kMask;
        return static_cast<int32_t>(static_cast<uint32_t>(seed_ >> (48 - bits)));
    }

    uint64_t seed_ = 0;
    double nextNextGaussian_ = 0;
    bool haveNextNextGaussian_ = false;
};

}  // namespace steve
