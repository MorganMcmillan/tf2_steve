// SteveWorld: block updates, redstone, scheduled ticks, pressure plates,
// block health and entity collision. TNT/explosions, fire, rails, minecarts
// and arrows live in their own files.
#include "steve/world.h"

#include <algorithm>
#include <cmath>

namespace steve {

namespace {
// AbstractPressurePlateBlock.TOUCH_AABB
const AABB kPlateTouchBox{0.125, 0.0, 0.125, 0.875, 0.25, 0.875};
constexpr int kPlateTickDelay = 20;  // AbstractPressurePlateBlock.getTickDelay

AABB cellBox(const BlockPos& p) { return AABB{0, 0, 0, 1, 1, 1}.move(p); }
}  // namespace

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
    if (state.is(BlockType::PressurePlate)) plates_.insert(pos);
    else if (old.is(BlockType::PressurePlate)) plates_.erase(pos);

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
    const PlaceResult result = validatePlacement(grid_, placement, hit, state, &cell);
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
        case BlockType::PressurePlate: return healthConfig_.pressurePlate;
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
    if (s.is(BlockType::Tnt) && enemy && healthConfig_.enemyDamageIgnitesTnt) tntCatchFire(pos, owner);
    return true;
}

bool SteveWorld::blastTnt(const BlockPos& pos) {
    const BlockState s = getBlockState(pos);
    if (!s.is(BlockType::Tnt)) return false;
    const BlockOwner owner = ownerOf(pos);
    removeBlock(pos);
    emit(WorldEventType::BlockDestroyed, pos, s);
    primeTnt(pos, owner, random_.nextInt(kTntFuse / 4) + kTntFuse / 8);  // TNTBlock.wasExploded: short random fuse
    emit(WorldEventType::TntPrimed, pos, BlockState::tnt());
    return true;
}

bool SteveWorld::canSupportRigidBlock(const BlockPos& pos) const {
    return getBlockState(pos).isFullBlock() || hooks_.worldSupportsFloor(pos.above());
}

void SteveWorld::onPlace(BlockState state, const BlockPos& pos, BlockState oldState) {
    switch (state.type()) {
        case BlockType::Tnt:
            // TNTBlock.onPlace
            if (oldState.type() != state.type() && hasNeighborSignal(pos)) {
                const BlockOwner owner = ownerOf(pos);
                tntCatchFire(pos, owner);
                removeBlock(pos);
            }
            break;
        case BlockType::Rail:
            // AbstractRailBlock.onPlace (RailBlock is not "straight", so no neighborChanged call)
            if (oldState.type() != state.type()) railUpdateDir(pos, state, true);
            break;
        default:
            break;
    }
}

void SteveWorld::onRemove(BlockState state, const BlockPos& pos, BlockState newState) {
    switch (state.type()) {
        case BlockType::PressurePlate:
            // AbstractPressurePlateBlock.onRemove
            if (state.type() != newState.type() && state.signal() > 0) {
                updateNeighborsAt(pos, BlockType::PressurePlate);
                updateNeighborsAt(pos.below(), BlockType::PressurePlate);
            }
            break;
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

void SteveWorld::neighborChanged(const BlockPos& pos, BlockType source, const BlockPos& fromPos) {
    const BlockState state = getBlockState(pos);
    switch (state.type()) {
        case BlockType::Tnt:
            // TNTBlock.neighborChanged
            if (hasNeighborSignal(pos)) {
                const BlockOwner owner = ownerOf(pos);
                tntCatchFire(pos, owner);
                removeBlock(pos);
            }
            break;
        case BlockType::PressurePlate:
            // AbstractPressurePlateBlock.updateShape: plate pops off without support below.
            if (fromPos == pos.below() && !(canSupportRigidBlock(pos.below()))) {
                removeBlock(pos);
                emit(WorldEventType::BlockDestroyed, pos, state);
            }
            break;
        case BlockType::Rail:
            railNeighborChanged(pos, state, source);
            break;
        default:
            break;
    }
    // Fire without anything to burn or stand on goes out (FireBlock.updateShape).
    if (hasFire(pos) && !fireCanSurvive(pos)) removeFire(pos);
}

// -------------------------------------------------------------- redstone ---

int SteveWorld::getDirectSignal(const BlockPos& pos, Direction dir) const {
    // AbstractPressurePlateBlock.getDirectSignal: strong power only straight down.
    const BlockState s = getBlockState(pos);
    return s.isSignalSource() && dir == Direction::Up ? s.signal() : 0;
}

int SteveWorld::getDirectSignalTo(const BlockPos& pos) const {
    int i = 0;
    i = std::max(i, getDirectSignal(pos.below(), Direction::Down));
    if (i >= 15) return i;
    i = std::max(i, getDirectSignal(pos.above(), Direction::Up));
    if (i >= 15) return i;
    i = std::max(i, getDirectSignal(pos.relative(Direction::North), Direction::North));
    if (i >= 15) return i;
    i = std::max(i, getDirectSignal(pos.relative(Direction::South), Direction::South));
    if (i >= 15) return i;
    i = std::max(i, getDirectSignal(pos.relative(Direction::West), Direction::West));
    if (i >= 15) return i;
    return std::max(i, getDirectSignal(pos.relative(Direction::East), Direction::East));
}

int SteveWorld::getSignal(const BlockPos& pos, Direction /*dir: plates signal all sides equally*/) const {
    const BlockState s = getBlockState(pos);
    // shouldCheckWeakPower == isRedstoneConductor: a conductor passes on the
    // strong power going into it; otherwise ask the block itself.
    return s.isRedstoneConductor() ? getDirectSignalTo(pos) : s.signal();
}

bool SteveWorld::hasNeighborSignal(const BlockPos& pos) const {
    return getSignal(pos.below(), Direction::Down) > 0 || getSignal(pos.above(), Direction::Up) > 0 ||
           getSignal(pos.relative(Direction::North), Direction::North) > 0 ||
           getSignal(pos.relative(Direction::South), Direction::South) > 0 ||
           getSignal(pos.relative(Direction::West), Direction::West) > 0 ||
           getSignal(pos.relative(Direction::East), Direction::East) > 0;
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
        if (t.kind == TickKind::PressurePlate) {
            // AbstractPressurePlateBlock.tick: re-check while powered.
            const BlockState s = getBlockState(t.pos);
            if (s.is(BlockType::PressurePlate) && s.signal() > 0) checkPressed(t.pos, s, s.signal());
        } else if (hasFire(t.pos)) {
            fireTick(t.pos);
        }
    }
}

void SteveWorld::tick() {
    ++gameTime_;
    runScheduledTicks();
    tickPlates();
    tickTnt();
    for (auto& cart : carts_) {
        if (!cart->removed) cart->tick(*this);
    }
    carts_.erase(std::remove_if(carts_.begin(), carts_.end(), [](const std::unique_ptr<Minecart>& c) { return c->removed; }),
                 carts_.end());
}

// ------------------------------------------------------- pressure plates ---

void SteveWorld::tickPlates() {
    // Entity.checkInsideBlocks -> AbstractPressurePlateBlock.entityInside for
    // every unpowered plate whose cell an enemy overlaps.
    std::vector<BlockPos> plates(plates_.begin(), plates_.end());
    for (const BlockPos& pos : plates) {
        const BlockState s = getBlockState(pos);
        if (!s.is(BlockType::PressurePlate) || s.signal() != 0) continue;
        if (hooks_.enemyInBox(cellBox(pos), ownerOf(pos).team)) checkPressed(pos, s, 0);
    }
}

void SteveWorld::checkPressed(const BlockPos& pos, BlockState state, int oldSignal) {
    // PressurePlateBlock.getSignalStrength, Sensitivity.MOBS: living enemies only.
    const int newSignal = hooks_.enemyInBox(kPlateTouchBox.move(pos), ownerOf(pos).team) ? 15 : 0;
    const bool wasOn = oldSignal > 0;
    const bool isOn = newSignal > 0;
    if (oldSignal != newSignal) {
        const BlockState next = BlockState::pressurePlate(isOn);
        setBlock(pos, next, 2);
        updateNeighborsAt(pos, BlockType::PressurePlate);
        updateNeighborsAt(pos.below(), BlockType::PressurePlate);
        state = next;
    }
    if (!isOn && wasOn) emit(WorldEventType::PlateOff, pos, state);
    else if (isOn && !wasOn) emit(WorldEventType::PlateOn, pos, state);
    if (isOn) scheduleTick(pos, TickKind::PressurePlate, kPlateTickDelay);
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
