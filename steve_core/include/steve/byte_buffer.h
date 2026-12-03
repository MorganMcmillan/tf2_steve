// Minimal stand-in for network.PacketBuffer: the varint/long encoding that
// BlockStateContainer.write/read uses. The engine adapter copies these bytes
// into a Source user message or bf_write.
//
// No exceptions: the Source SDK builds with C++ exceptions disabled. A read
// past the end, or a malformed value, sets failed() and returns zero/empty;
// callers check failed() before trusting what they read.
#pragma once

#include <cstdint>
#include <vector>

namespace steve {

class ByteWriter {
public:
    void writeByte(uint8_t b) { bytes_.push_back(b); }
    void writeVarInt(int32_t value) {
        uint32_t v = static_cast<uint32_t>(value);
        while (v & ~0x7Fu) {
            bytes_.push_back(static_cast<uint8_t>((v & 0x7F) | 0x80));
            v >>= 7;
        }
        bytes_.push_back(static_cast<uint8_t>(v));
    }
    void writeLong(uint64_t v) {  // big-endian, like Java's DataOutput
        for (int i = 7; i >= 0; --i) bytes_.push_back(static_cast<uint8_t>(v >> (i * 8)));
    }
    void writeLongArray(const std::vector<uint64_t>& a) {
        writeVarInt(static_cast<int32_t>(a.size()));
        for (uint64_t v : a) writeLong(v);
    }
    const std::vector<uint8_t>& bytes() const { return bytes_; }

private:
    std::vector<uint8_t> bytes_;
};

class ByteReader {
public:
    explicit ByteReader(const std::vector<uint8_t>& bytes) : data_(bytes.data()), size_(bytes.size()) {}
    ByteReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    uint8_t readByte() {
        if (pos_ >= size_) {
            failed_ = true;
            return 0;
        }
        return data_[pos_++];
    }
    int32_t readVarInt() {
        uint32_t result = 0;
        for (int shift = 0; shift < 35; shift += 7) {
            const uint8_t b = readByte();
            if (failed_) return 0;
            result |= static_cast<uint32_t>(b & 0x7F) << shift;
            if (!(b & 0x80)) return static_cast<int32_t>(result);
        }
        failed_ = true;  // VarInt too big
        return 0;
    }
    uint64_t readLong() {
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | readByte();
        return failed_ ? 0 : v;
    }
    std::vector<uint64_t> readLongArray() {
        const int32_t n = readVarInt();
        if (failed_ || n < 0 || static_cast<size_t>(n) * 8 > size_ - pos_) {
            failed_ = true;
            return {};
        }
        std::vector<uint64_t> a(static_cast<size_t>(n));
        for (auto& v : a) v = readLong();
        return a;
    }
    void fail() { failed_ = true; }
    bool failed() const { return failed_; }
    bool atEnd() const { return pos_ == size_; }

private:
    const uint8_t* data_;
    size_t size_;
    size_t pos_ = 0;
    bool failed_ = false;
};

}  // namespace steve
