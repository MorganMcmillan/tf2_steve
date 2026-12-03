// Network messages for the grid, adapted from SChangeBlockPacket,
// SMultiBlockChangePacket and SChunkDataPacket (1.14.4).
//
// The server collects BlockGrid::takeChanges() and SteveWorld::takeFireChanges()
// each tick, encodes them here, and the engine sends the bytes in a user
// message. Clients decode into their own BlockGrid. A joining client gets
// a Clear message and then one Section message per section, a few per tick, so
// the reliable stream never holds the whole grid at once.
#pragma once

#include <cstdint>
#include <vector>

#include "steve/block_grid.h"
#include "steve/byte_buffer.h"

namespace steve {
namespace net {

enum class MessageType : uint8_t {
    BlockChange = 0,       // SChangeBlockPacket: one block
    MultiBlockChange = 1,  // SMultiBlockChangePacket: several blocks in one section
    Section = 2,           // SChunkDataPacket: one whole section (join sync)
    FireChange = 3,        // fire lit / put out (fire is kept beside the grid)
    Clear = 4,             // forget every block (starts a join sync)
};

// BlockPos.asLong / BlockPos.of: 26 bits X, 12 bits Y, 26 bits Z.
int64_t packBlockPos(const BlockPos& p);
BlockPos unpackBlockPos(int64_t packed);

// One message per section touched (single-block sections use BlockChange).
std::vector<std::vector<uint8_t>> encodeBlockChanges(const std::vector<BlockChange>& changes);
std::vector<uint8_t> encodeClear();
// Empty if there is no section there.
std::vector<uint8_t> encodeSection(const BlockGrid& grid, const BlockPos& sectionPos);
std::vector<uint8_t> encodeFireChanges(const std::vector<FireChange>& changes);

// Client side. Applies a message to `grid` (block messages) or appends to
// `fireOut` (fire messages). Returns false on malformed input; block changes
// read before the error may already be applied (the next full sync fixes them).
bool decodeMessage(const std::vector<uint8_t>& message, BlockGrid& grid, std::vector<FireChange>* fireOut = nullptr);

}  // namespace net
}  // namespace steve
