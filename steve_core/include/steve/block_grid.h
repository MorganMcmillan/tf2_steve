// The grid layer: Steve's blocks for the whole map, stored as sparse 16^3
// sections. This stands in for World/Chunk in the ported code (getBlockState,
// setBlock) and is what the Source grid entity wraps.
//
// Every change marks its section dirty so the engine can rebuild that
// section's collision mesh and render mesh, and send the change to clients.
#pragma once

#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "steve/chunk_section.h"
#include "steve/direction.h"

namespace steve {

struct BlockChange {
    BlockPos pos;
    BlockState state;
};

// Fire lives beside the grid (see SteveWorld); changes travel the same way.
struct FireChange {
    BlockPos pos;
    bool lit;
    int team = -1;    // < 0: ordinary fire; else a team's flint and steel fire
    int attach = -1;  // Direction from the fire into the surface it was lit on; -1 = none
};

class BlockGrid {
public:
    BlockState getBlockState(const BlockPos& pos) const;
    // Returns the previous state. Setting the same state is a no-op that
    // records nothing.
    BlockState setBlockState(const BlockPos& pos, BlockState state);

    // Sections whose contents changed since the last takeDirtySections().
    // Section coords are block coords >> 4.
    std::vector<BlockPos> takeDirtySections();
    // Individual changes since the last takeChanges(), for incremental
    // network messages (SChangeBlockPacket / SMultiBlockChangePacket).
    std::vector<BlockChange> takeChanges();

    const ChunkSection* section(const BlockPos& sectionPos) const;
    std::vector<BlockPos> nonEmptySections() const;

    // One section for a joining client (SChunkDataPacket, one chunk at a time).
    // writeSection writes nothing if the section is empty and returns false.
    bool writeSection(const BlockPos& sectionPos, ByteWriter& out) const;
    // Replaces that section. On malformed input returns false and leaves the grid unchanged.
    bool readSection(ByteReader& in);

    void clear();

    static BlockPos sectionOf(const BlockPos& p) { return {p.x >> 4, p.y >> 4, p.z >> 4}; }

private:
    std::unordered_map<BlockPos, std::unique_ptr<ChunkSection>, BlockPosHash> sections_;
    std::unordered_set<BlockPos, BlockPosHash> dirty_;
    std::vector<BlockChange> changes_;
};

}  // namespace steve
