#include "steve/chunk_section.h"

#include <utility>

namespace steve {

int PalettedContainer::globalBits() {
    // MathHelper.ceillog2(registry.size())
    int bits = 0;
    while ((1 << bits) < BlockState::kCount) ++bits;
    return bits;
}

PalettedContainer::PalettedContainer() : storage_(4, kSize) {
    bits_ = 0;
    setBits(4);
}

void PalettedContainer::setBits(int bits, bool forceExact) {
    if (bits == bits_) return;
    bits_ = bits;
    if (bits_ <= 4) {
        bits_ = 4;
        global_ = false;
        linearSize_ = 0;
    } else {
        global_ = true;
        bits_ = forceExact ? bits : globalBits();
    }
    idFor(BlockState::air());  // palette.idFor(defaultValue)
    storage_ = BitArray(bits_, kSize);
}

int PalettedContainer::idFor(BlockState s) {
    if (global_) return s.id();
    for (int i = 0; i < linearSize_; ++i)
        if (linear_[i] == s) return i;
    if (linearSize_ < (1 << bits_)) {
        linear_[linearSize_] = s;
        return linearSize_++;
    }
    return onResize(bits_ + 1, s);
}

bool PalettedContainer::valueFor(int paletteId, BlockState& out) const {
    if (global_) {
        if (paletteId < 0 || paletteId >= BlockState::kCount) return false;
        out = BlockState::fromId(static_cast<BlockState::Id>(paletteId));
        return true;
    }
    if (paletteId < 0 || paletteId >= linearSize_) return false;
    out = linear_[paletteId];
    return true;
}

int PalettedContainer::onResize(int bits, BlockState s) {
    // Copy the old storage and palette, grow, then re-insert every entry.
    BitArray oldStorage = storage_;
    const auto oldLinear = linear_;
    const int oldLinearSize = linearSize_;
    const bool oldGlobal = global_;
    setBits(bits);
    for (int i = 0; i < oldStorage.size(); ++i) {
        const int id = oldStorage.get(i);
        BlockState v;
        bool ok;
        if (oldGlobal) {
            ok = id < BlockState::kCount;
            v = BlockState::fromId(static_cast<BlockState::Id>(id));
        } else {
            ok = id < oldLinearSize;
            if (ok) v = oldLinear[id];
        }
        if (ok) storage_.set(i, idFor(v));
    }
    return idFor(s);
}

BlockState PalettedContainer::get(int i) const {
    BlockState s;
    return valueFor(storage_.get(i), s) ? s : BlockState::air();
}

BlockState PalettedContainer::getAndSet(int i, BlockState s) {
    const int id = idFor(s);
    const int oldId = storage_.getAndSet(i, id);
    BlockState old;
    return valueFor(oldId, old) ? old : BlockState::air();
}

void PalettedContainer::write(ByteWriter& out) const {
    out.writeByte(static_cast<uint8_t>(bits_));
    if (!global_) {  // BlockStatePaletteLinear.write; the global palette writes nothing
        out.writeVarInt(linearSize_);
        for (int i = 0; i < linearSize_; ++i) out.writeVarInt(linear_[i].id());
    }
    out.writeLongArray(storage_.raw());
}

bool PalettedContainer::read(ByteReader& in) {
    const int bits = in.readByte();
    if (in.failed() || bits < 4 || bits > 16) return false;
    if (bits != bits_) setBits(bits, true);
    if (!global_) {
        const int n = in.readVarInt();
        if (in.failed() || n < 0 || n > (1 << bits_)) return false;
        for (int i = 0; i < n; ++i) {
            const int id = in.readVarInt();
            if (in.failed() || id < 0 || id >= BlockState::kCount) return false;
            linear_[i] = BlockState::fromId(static_cast<BlockState::Id>(id));
        }
        linearSize_ = n;
    }
    std::vector<uint64_t> raw = in.readLongArray();
    if (in.failed() || raw.size() != BitArray::wordsFor(bits_, kSize)) return false;
    storage_ = BitArray(bits_, kSize, std::move(raw));
    return true;
}

BlockState ChunkSection::setBlockState(int x, int y, int z, BlockState s) {
    const BlockState old = states_.getAndSet(x, y, z, s);
    if (!old.isAir()) --nonEmptyBlockCount_;
    if (!s.isAir()) ++nonEmptyBlockCount_;
    return old;
}

void ChunkSection::write(ByteWriter& out) const {
    // Chunk packet layout: short non-air count, then the container.
    out.writeByte(static_cast<uint8_t>(nonEmptyBlockCount_ >> 8));
    out.writeByte(static_cast<uint8_t>(nonEmptyBlockCount_ & 0xFF));
    states_.write(out);
}

bool ChunkSection::read(ByteReader& in) {
    in.readByte();  // the sender's non-air count; recounted below rather than trusted
    in.readByte();
    if (in.failed() || !states_.read(in)) return false;
    nonEmptyBlockCount_ = 0;
    for (int i = 0; i < PalettedContainer::kSize; ++i) {
        if (!states_.get(i & 15, i >> 8, (i >> 4) & 15).isAir()) ++nonEmptyBlockCount_;
    }
    return true;
}

}  // namespace steve
