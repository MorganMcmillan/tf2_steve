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

void BlockGrid::writeFull(ByteWriter& out) const {
    out.writeVarInt(static_cast<int32_t>(sections_.size()));
    for (const auto& kv : sections_) {
        out.writeVarInt(kv.first.x);
        out.writeVarInt(kv.first.y);
        out.writeVarInt(kv.first.z);
        kv.second->write(out);
    }
}

bool BlockGrid::readFull(ByteReader& in) {
    std::unordered_map<BlockPos, std::unique_ptr<ChunkSection>, BlockPosHash> incoming;
    const int32_t n = in.readVarInt();
    if (in.failed() || n < 0) return false;
    for (int32_t i = 0; i < n; ++i) {
        const int32_t x = in.readVarInt(), y = in.readVarInt(), z = in.readVarInt();
        std::unique_ptr<ChunkSection> section(new ChunkSection());
        if (in.failed() || !section->read(in)) return false;
        if (!section->isEmpty()) incoming[BlockPos{x, y, z}] = std::move(section);
    }
    // Everything that existed before or exists now needs a rebuild.
    for (const auto& kv : sections_) dirty_.insert(kv.first);
    for (const auto& kv : incoming) dirty_.insert(kv.first);
    sections_ = std::move(incoming);
    changes_.clear();
    return true;
}

void BlockGrid::clear() {
    for (const auto& kv : sections_) dirty_.insert(kv.first);
    sections_.clear();
    changes_.clear();
}

}  // namespace steve
