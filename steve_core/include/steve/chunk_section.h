// Adaptation of world.chunk.BlockStateContainer, BlockStatePaletteLinear and
// ChunkSection (1.14.4).
//
// Kept from Minecraft: 16x16x16 sections, YZX index order, a linear palette
// up to 4 bits that grows on demand, and the same write/read wire layout.
// Changed: Steve's registry has 30 states, so the global palette needs only
// 5 bits. The hash-map palette tier (5..8 bits) would never be smaller than
// that, so it is dropped and >4 bits goes straight to the global palette.
// The cross-thread lock is dropped; the grid is touched from the game thread.
#pragma once

#include <array>
#include <cstdint>

#include "steve/bit_array.h"
#include "steve/block_state.h"
#include "steve/byte_buffer.h"

namespace steve {

class PalettedContainer {
public:
    static constexpr int kSize = 4096;

    PalettedContainer();

    BlockState get(int x, int y, int z) const { return get(index(x, y, z)); }
    BlockState getAndSet(int x, int y, int z, BlockState s) { return getAndSet(index(x, y, z), s); }

    // BlockStateContainer.write(PacketBuffer) / read(PacketBuffer).
    void write(ByteWriter& out) const;
    bool read(ByteReader& in);  // false on malformed input

    int bits() const { return bits_; }
    bool usesGlobalPalette() const { return global_; }

private:
    // BlockStateContainer.getIndex: y << 8 | z << 4 | x
    static int index(int x, int y, int z) { return y << 8 | z << 4 | x; }

    BlockState get(int i) const;
    BlockState getAndSet(int i, BlockState s);
    int idFor(BlockState s);                       // BlockStatePaletteLinear.idFor (may resize)
    bool valueFor(int paletteId, BlockState& out) const;
    void setBits(int bits, bool forceExact = false);  // BlockStateContainer.setBits
    int onResize(int bits, BlockState s);          // BlockStateContainer.onResize

    static int globalBits();

    BitArray storage_;
    std::array<BlockState, 16> linear_{};  // linear palette values
    int linearSize_ = 0;
    int bits_ = 0;
    bool global_ = false;
};

class ChunkSection {
public:
    static constexpr int kSizeBits = 4;
    static constexpr int kSize = 16;

    BlockState getBlockState(int x, int y, int z) const { return states_.get(x, y, z); }
    // ChunkSection.setBlockState: returns the previous state and keeps the
    // non-air count used by isEmpty().
    BlockState setBlockState(int x, int y, int z, BlockState s);
    bool isEmpty() const { return nonEmptyBlockCount_ == 0; }
    int nonEmptyBlockCount() const { return nonEmptyBlockCount_; }

    void write(ByteWriter& out) const;
    bool read(ByteReader& in);  // false on malformed input

private:
    PalettedContainer states_;
    int16_t nonEmptyBlockCount_ = 0;
};

}  // namespace steve
