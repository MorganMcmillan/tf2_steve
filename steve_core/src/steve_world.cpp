// SteveWorld: block updates, scheduled ticks,
// block health and entity collision. TNT/explosions, fire, rails, minecarts
// and arrows live in their own files.
#include "steve/world.h"

#include <algorithm>
#include <cmath>

namespace steve {

SteveWorld::SteveWorld(WorldHooks& hooks, int64_t seed) : hooks_(hooks), random_(seed) {}

void SteveWorld::emit(WorldEventType type, const BlockPos& pos, BlockState state) {
    hooks_.onEvent(WorldEvent{type, pos.center(), pos, state});
}

// ---------------------------------------------------------------- blocks ---

bool SteveWorld::setBlock(const BlockPos& pos, BlockState state, int flags) {
    const BlockState old = grid_.getBlockState(pos);
    if (old == state) return false;
    grid_.setBlockState(pos, state);

    // Fire is replaceable: a block placed into a burning cell puts it out.
    if (!state.isAir() && hasFire(pos)) removeFire(pos);
    if (!old.isAir() && old.type() != state.type()) {
        owners_.erase(pos);
        if (damage_.erase(pos)) damageChanges_.emplace_back(pos, 0.0f);
    }

    // Chunk.setBlockState: old.onRemove then new.onPlace, then World.setBlock
    // notifies neighbours when flag 1 is set.
    onRemove(old, pos, state);
    if (grid_.getBlockState(pos) == state) onPlace(state, pos, old);
    if ((flags & kNotifyNeighbors) && grid_.getBlockState(pos) == state) {
        updateNeighborsAt(pos, state.isAir() ? old.type() : state.type());
    }
    return true;
}

PlaceResult SteveWorld::tryPlace(const PlacementWorld& placement, const PlacementHit& hit, BlockState state,
                                 const BlockOwner& owner, BlockPos* placedAt) {
    BlockPos cell;
    const PlaceResult result = validatePlacement(grid_, placement, hit, state, &cell, &state);
    if (result != PlaceResult::Placed) return result;
    if (hasFire(cell)) removeFire(cell);
    owners_[cell] = owner;  // before setBlock so onPlace (e.g. TNT priming) sees the owner
    setBlock(cell, state);
    if (placedAt) *placedAt = cell;
    return PlaceResult::Placed;
}

BlockOwner SteveWorld::ownerOf(const BlockPos& pos) const {
    auto it = owners_.find(pos);
    return it == owners_.end() ? BlockOwner{} : it->second;
}

int SteveWorld::countOwnedBy(int playerId) const {
    int n = 0;
    for (const auto& kv : owners_)
        if (kv.second.playerId == playerId && !getBlockState(kv.first).isAir()) ++n;
    return n;
}

float SteveWorld::maxHealthOf(const BlockPos& pos) const {
    switch (getBlockState(pos).type()) {
        case BlockType::Wool: return healthConfig_.wool;
        case BlockType::Tnt: return healthConfig_.tnt;
        case BlockType::Rail: return healthConfig_.rail;
        case BlockType::Ladder: return healthConfig_.ladder;
        case BlockType::Ice: return healthConfig_.ice;
        case BlockType::Planks: return healthConfig_.planks;
        case BlockType::EndStone: return healthConfig_.endStone;
        case BlockType::Obsidian: return healthConfig_.obsidian;
        case BlockType::Air: return 0;
    }
    return 0;
}

float SteveWorld::damageFractionOf(const BlockPos& pos) const {
    const float max = maxHealthOf(pos);
    const auto it = damage_.find(pos);
    if (max <= 0 || it == damage_.end()) return 0.0f;
    return std::min(1.0f, it->second / max);
}

std::vector<std::pair<BlockPos, float>> SteveWorld::damagedBlocks() const {
    std::vector<std::pair<BlockPos, float>> out;
    for (const auto& kv : damage_) {
        const float f = damageFractionOf(kv.first);
        if (f > 0.0f) out.emplace_back(kv.first, f);
    }
    return out;
}

std::vector<std::pair<BlockPos, float>> SteveWorld::takeDamageChanges() {
    std::vector<std::pair<BlockPos, float>> out;
    out.swap(damageChanges_);
    return out;
}

float SteveWorld::healthOf(const BlockPos& pos) const {
    const BlockState s = getBlockState(pos);
    if (s.isAir()) return 0;
    const float max = maxHealthOf(pos);
    auto it = damage_.find(pos);
    return it == damage_.end() ? max : std::max(0.0f, max - it->second);
}

bool SteveWorld::damageBlock(const BlockPos& pos, float amount, int attackerTeam) {
    const BlockState s = getBlockState(pos);
    if (s.isAir() || amount <= 0) return false;
    damage_[pos] += amount;
    if (healthOf(pos) > 0) {
        damageChanges_.emplace_back(pos, damageFractionOf(pos));
        return false;
    }
    const BlockOwner owner = ownerOf(pos);
    const bool enemy = attackerTeam != owner.team;
    removeBlock(pos);
    emit(WorldEventType::BlockDestroyed, pos, s);
    if (s.is(BlockType::Tnt) && enemy && healthConfig_.enemyDamageIgnitesTnt) tntCatchFire(pos, owner, attackerTeam);
    return true;
}

bool SteveWorld::blastTnt(const BlockPos& pos, int primerTeam) {
    const BlockState s = getBlockState(pos);
    if (!s.is(BlockType::Tnt)) return false;
    const BlockOwner owner = ownerOf(pos);
    removeBlock(pos);
    emit(WorldEventType::BlockDestroyed, pos, s);
    // TNTBlock.wasExploded: short random fuse
    primeTnt(pos, owner, random_.nextInt(kTntFuse / 4) + kTntFuse / 8).visualTeam = primerTeam;
    emit(WorldEventType::TntPrimed, pos, BlockState::tnt());
    return true;
}

int SteveWorld::airblastTnt(const Vec3d& center, double radius, const Vec3d& dir, const BlockOwner& owner) {
    int moved = 0;
    for (PrimedTnt& t : tnt_) {
        if (t.removed || (t.visualTeam > 0 ? t.visualTeam : t.owner.team) == owner.team) continue;
        const Vec3d mid = {t.pos.x, t.pos.y + PrimedTnt::kHeight / 2, t.pos.z};
        const Vec3d d = {mid.x - center.x, mid.y - center.y, mid.z - center.z};
        if (d.x * d.x + d.y * d.y + d.z * d.z > radius * radius) continue;
        t.delta = {dir.x * 0.8, dir.y * 0.8 + 0.1, dir.z * 0.8};
        t.onGround = false;
        t.owner = owner;
        t.visualTeam = owner.team;
        ++moved;
    }
    return moved;
}

bool SteveWorld::canSupportRigidBlock(const BlockPos& pos) const {
    return getBlockState(pos).isFullBlock() || hooks_.worldSupportsFloor(pos.above());
}

void SteveWorld::onPlace(BlockState state, const BlockPos& pos, BlockState oldState) {
    switch (state.type()) {
        case BlockType::Rail:
            // AbstractRailBlock.onPlace (RailBlock is not "straight", so no neighborChanged call)
            if (oldState.type() != state.type()) railUpdateDir(pos, state, true);
            break;
        default:
            break;
    }
}

void SteveWorld::onRemove(BlockState state, const BlockPos& pos, BlockState /*newState*/) {
    switch (state.type()) {
        case BlockType::Rail:
            // AbstractRailBlock.onRemove
            if (isAscending(state.railShape())) updateNeighborsAt(pos.above(), BlockType::Rail);
            break;
        default:
            break;
    }
}

void SteveWorld::updateNeighborsAt(const BlockPos& pos, BlockType source) {
    // World.updateNeighborsAt order: west, east, below, above, north, south.
    neighborChanged(pos.relative(Direction::West), source, pos);
    neighborChanged(pos.relative(Direction::East), source, pos);
    neighborChanged(pos.below(), source, pos);
    neighborChanged(pos.above(), source, pos);
    neighborChanged(pos.relative(Direction::North), source, pos);
    neighborChanged(pos.relative(Direction::South), source, pos);
}

void SteveWorld::neighborChanged(const BlockPos& pos, BlockType /*source*/, const BlockPos& fromPos) {
    // LadderBlock.updateShape: a ladder whose wall is gone drops off.
    const BlockState s = getBlockState(pos);
    if (s.isLadder() && fromPos == pos.relative(opposite(s.facing()))) {
        const BlockPos wall = fromPos;
        if (!getBlockState(wall).isFullBlock() && !hooks_.worldSupportsWall(wall, s.facing())) {
            removeBlock(pos);
            emit(WorldEventType::BlockDestroyed, pos, s);
            return;
        }
    }
    // Fire without anything to burn or stand on goes out (FireBlock.updateShape).
    if (hasFire(pos) && !fireCanSurvive(pos)) removeFire(pos);
}

// ---------------------------------------------------------------- ticks ---

void SteveWorld::scheduleTick(const BlockPos& pos, TickKind kind, int delay) {
    if (!scheduled_.insert(TickKey{pos, kind}).second) return;
    ticks_.push(ScheduledTick{gameTime_ + delay, tickSeq_++, pos, kind});
}

void SteveWorld::runScheduledTicks() {
    while (!ticks_.empty() && ticks_.top().time <= gameTime_) {
        const ScheduledTick t = ticks_.top();
        ticks_.pop();
        scheduled_.erase(TickKey{t.pos, t.kind});
        if (hasFire(t.pos)) fireTick(t.pos);
    }
}

void SteveWorld::tick() {
    ++gameTime_;
    runScheduledTicks();
    tickTnt();
    for (auto& cart : carts_) {
        if (!cart->removed) cart->tick(*this);
    }
    carts_.erase(std::remove_if(carts_.begin(), carts_.end(), [](const std::unique_ptr<Minecart>& c) { return c->removed; }),
                 carts_.end());
}

// ------------------------------------------------------------- movement ---

double SteveWorld::collideAxis(Axis axis, const AABB& box, double distance, bool includeWorld) const {
    if (distance == 0) return 0;
    // VoxelShapes.collide over Steve's blocks: the swept range on `axis`,
    // overlapping (minus epsilon) on the other two.
    constexpr double kEps = 1.0E-7;
    AABB swept = box;
    if (axis == Axis::X) (distance > 0 ? swept.maxX : swept.minX) += distance;
    if (axis == Axis::Y) (distance > 0 ? swept.maxY : swept.minY) += distance;
    if (axis == Axis::Z) (distance > 0 ? swept.maxZ : swept.minZ) += distance;
    const int x0 = static_cast<int>(std::floor(swept.minX - kEps)) - 1, x1 = static_cast<int>(std::floor(swept.maxX + kEps)) + 1;
    const int y0 = static_cast<int>(std::floor(swept.minY - kEps)) - 1, y1 = static_cast<int>(std::floor(swept.maxY + kEps)) + 1;
    const int z0 = static_cast<int>(std::floor(swept.minZ - kEps)) - 1, z1 = static_cast<int>(std::floor(swept.maxZ + kEps)) + 1;

    for (int y = y0; y <= y1; ++y)
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x) {
                const BlockPos p{x, y, z};
                const Shape shape = getBlockState(p).collisionShape();
                if (shape.isEmpty()) continue;
                const AABB o = shape.box->move(p);
                double bMin, bMax, oMin, oMax;
                bool overlapOthers;
                if (axis == Axis::X) {
                    overlapOthers = o.maxY > box.minY + kEps && o.minY < box.maxY - kEps && o.maxZ > box.minZ + kEps && o.minZ < box.maxZ - kEps;
                    bMin = box.minX; bMax = box.maxX; oMin = o.minX; oMax = o.maxX;
                } else if (axis == Axis::Y) {
                    overlapOthers = o.maxX > box.minX + kEps && o.minX < box.maxX - kEps && o.maxZ > box.minZ + kEps && o.minZ < box.maxZ - kEps;
                    bMin = box.minY; bMax = box.maxY; oMin = o.minY; oMax = o.maxY;
                } else {
                    overlapOthers = o.maxX > box.minX + kEps && o.minX < box.maxX - kEps && o.maxY > box.minY + kEps && o.minY < box.maxY - kEps;
                    bMin = box.minZ; bMax = box.maxZ; oMin = o.minZ; oMax = o.maxZ;
                }
                if (!overlapOthers) continue;
                if (distance > 0 && oMin >= bMax - kEps) distance = std::min(distance, oMin - bMax);
                else if (distance < 0 && oMax <= bMin + kEps) distance = std::max(distance, oMax - bMin);
            }
    if (std::fabs(distance) < kEps) distance = 0;
    if (!includeWorld) return distance;
    // Brushes: take whichever stops first.
    const double world = hooks_.worldCollide(axis, box, distance);
    return std::fabs(world) < std::fabs(distance) ? world : distance;
}

Vec3d SteveWorld::collide(const AABB& start, const Vec3d& delta, bool includeWorld) const {
    // Entity.collideBoundingBox: Y first, then the smaller of X/Z last.
    AABB box = start;
    double dx = delta.x, dy = delta.y, dz = delta.z;
    if (dy != 0) {
        dy = collideAxis(Axis::Y, box, dy, includeWorld);
        if (dy != 0) box = {box.minX, box.minY + dy, box.minZ, box.maxX, box.maxY + dy, box.maxZ};
    }
    const bool zFirst = std::fabs(dx) < std::fabs(dz);
    if (zFirst && dz != 0) {
        dz = collideAxis(Axis::Z, box, dz, includeWorld);
        if (dz != 0) box = {box.minX, box.minY, box.minZ + dz, box.maxX, box.maxY, box.maxZ + dz};
    }
    if (dx != 0) {
        dx = collideAxis(Axis::X, box, dx, includeWorld);
        if (!zFirst && dx != 0) box = {box.minX + dx, box.minY, box.minZ, box.maxX + dx, box.maxY, box.maxZ};
    }
    if (!zFirst && dz != 0) dz = collideAxis(Axis::Z, box, dz, includeWorld);
    return {dx, dy, dz};
}

}  // namespace steve
