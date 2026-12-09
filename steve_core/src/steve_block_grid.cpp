#include "steve/block_grid.h"


namespace steve {

BlockState BlockGrid::getBlockState(const BlockPos& pos) const {
    auto it = sections_.find(sectionOf(pos));
    if (it == sections_.end()) return BlockState::air();
    return it->second->getBlockState(pos.x & 15, pos.y & 15, pos.z & 15);
}

BlockState BlockGrid::setBlockState(const BlockPos& pos, BlockState state) {
    const BlockPos key = sectionOf(pos);
    auto it = sections_.find(key);
    if (it == sections_.end()) {
        if (state.isAir()) return BlockState::air();
        it = sections_.emplace(key, std::make_unique<ChunkSection>()).first;
    }
    const BlockState old = it->second->setBlockState(pos.x & 15, pos.y & 15, pos.z & 15, state);
    if (old != state) {
        dirty_.insert(key);
        // Face culling reads neighbours, so a block on a section edge changes the next section's mesh too.
        for (int d = 0; d < 6; ++d) {
            const int s = d % 2 ? 1 : -1, ax = d / 2;
            dirty_.insert(sectionOf({pos.x + (ax == 0) * s, pos.y + (ax == 1) * s, pos.z + (ax == 2) * s}));
        }
        changes_.push_back({pos, state});
    }
    if (it->second->isEmpty()) sections_.erase(it);
    return old;
}

std::vector<BlockPos> BlockGrid::takeDirtySections() {
    std::vector<BlockPos> out(dirty_.begin(), dirty_.end());
    dirty_.clear();
    return out;
}

std::vector<BlockChange> BlockGrid::takeChanges() {
    std::vector<BlockChange> out;
    out.swap(changes_);
    return out;
}

const ChunkSection* BlockGrid::section(const BlockPos& sectionPos) const {
    auto it = sections_.find(sectionPos);
    return it == sections_.end() ? nullptr : it->second.get();
}

std::vector<BlockPos> BlockGrid::nonEmptySections() const {
    std::vector<BlockPos> out;
    out.reserve(sections_.size());
    for (const auto& kv : sections_) out.push_back(kv.first);
    return out;
}

bool BlockGrid::writeSection(const BlockPos& pos, ByteWriter& out) const {
    const ChunkSection* s = section(pos);
    if (!s) return false;
    out.writeVarInt(pos.x);
    out.writeVarInt(pos.y);
    out.writeVarInt(pos.z);
    s->write(out);
    return true;
}

bool BlockGrid::readSection(ByteReader& in) {
    const int32_t x = in.readVarInt(), y = in.readVarInt(), z = in.readVarInt();
    std::unique_ptr<ChunkSection> s(new ChunkSection());
    if (in.failed() || !s->read(in)) return false;
    const BlockPos pos{x, y, z};
    if (s->isEmpty()) sections_.erase(pos);
    else sections_[pos] = std::move(s);
    dirty_.insert(pos);
    // Neighbours were meshed against the old (or missing) section.
    for (int d = 0; d < 6; ++d) {
        const int s = d % 2 ? 1 : -1, ax = d / 2;
        dirty_.insert({pos.x + (ax == 0) * s, pos.y + (ax == 1) * s, pos.z + (ax == 2) * s});
    }
    return true;
}

void BlockGrid::clear() {
    for (const auto& kv : sections_) dirty_.insert(kv.first);
    sections_.clear();
    changes_.clear();
}

}  // namespace steve
