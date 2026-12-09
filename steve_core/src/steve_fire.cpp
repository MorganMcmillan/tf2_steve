// FireBlock (1.14.4), adapted.
//
// Minecraft stores fire as a block in an air cell. Steve's grid keeps it in
// a side table instead (cell -> AGE 0..15), so fire never takes a palette
// slot and placement treats a burning cell as empty (fire is replaceable).
// Only Steve's blocks burn: wool (flame 30 / burn 60), TNT (15 / 100) and the team planks (5 / 20).
//
// Removed from the Java: rain, humidity, nether/soul sand fire sources and
// the area-loaded check. Difficulty is fixed at Normal (id 2).
#include <cmath>

#include "steve/world.h"

namespace steve {

namespace {
constexpr int kFireTickDelay = 30;  // FireBlock.getTickDelay
constexpr int kDifficultyId = 2;    // Difficulty.NORMAL
}  // namespace

int SteveWorld::fireAge(const BlockPos& pos) const {
    auto it = fire_.find(pos);
    return it == fire_.end() ? -1 : it->second.age;
}

BlockOwner SteveWorld::fireOwner(const BlockPos& pos) const {
    auto it = fire_.find(pos);
    return it == fire_.end() ? BlockOwner() : it->second.owner;
}

std::vector<FireChange> SteveWorld::allFires() const {
    std::vector<FireChange> out;
    out.reserve(fire_.size());
    for (const auto& kv : fire_) out.push_back({kv.first, true, kv.second.owner.team, kv.second.attach});
    return out;
}

std::vector<BlockPos> SteveWorld::fireCells() const {
    std::vector<BlockPos> out;
    out.reserve(fire_.size());
    for (const auto& kv : fire_) out.push_back(kv.first);
    return out;
}

std::vector<FireChange> SteveWorld::takeFireChanges() {
    std::vector<FireChange> out;
    out.swap(fireChanges_);
    return out;
}

void SteveWorld::setFire(const BlockPos& pos, int age, const BlockOwner& owner, int attach) {
    const bool isNew = !hasFire(pos);
    FireCell& cell = fire_[pos];
    cell.age = age;
    if (isNew) {
        cell.owner = owner;
        cell.attach = attach;
        fireChanges_.push_back({pos, true, owner.team, attach});
        emit(WorldEventType::FireIgnited, pos, BlockState::air());
        // FireBlock.onPlace
        if (!fireCanSurvive(pos)) {
            removeFire(pos);
            return;
        }
        scheduleTick(pos, TickKind::Fire, kFireTickDelay + random_.nextInt(10));
    }
}

void SteveWorld::removeFire(const BlockPos& pos) {
    if (fire_.erase(pos)) {
        fireChanges_.push_back({pos, false});
        emit(WorldEventType::FireExtinguished, pos, BlockState::air());
    }
}

bool SteveWorld::ignite(const BlockPos& cell) {
    // FlintAndSteelItem.useOn: only into an empty cell where fire can survive.
    if (!getBlockState(cell).isAir() || hasFire(cell) || hooks_.cellInsideWorldGeometry(cell)) return false;
    if (!fireCanSurvive(cell)) return false;
    setFire(cell, 0);
    return hasFire(cell);
}

bool SteveWorld::igniteTeam(const BlockPos& cell, Direction into, const BlockOwner& owner) {
    // Unlike ignite, a brush poking into the cell is fine: the fire clings to that surface.
    if (!getBlockState(cell).isAir() || hasFire(cell)) return false;
    setFire(cell, 0, owner, static_cast<int>(into));
    return hasFire(cell);
}

bool SteveWorld::igniteTnt(const BlockPos& pos, const BlockOwner& owner) {
    // TNTBlock.use with flint and steel: catchFire, then the block is removed.
    if (!getBlockState(pos).is(BlockType::Tnt)) return false;
    removeBlock(pos);
    tntCatchFire(pos, owner);
    return true;
}

void SteveWorld::extinguish(const BlockPos& cell) { removeFire(cell); }

int SteveWorld::extinguishInRadius(const Vec3d& center, double radius) {
    int n = 0;
    for (const BlockPos& p : fireCells()) {
        if (p.center().distanceToSqr(center) <= radius * radius) {
            removeFire(p);
            ++n;
        }
    }
    return n;
}

bool SteveWorld::attachedSurfaceSolid(const BlockPos& pos) const {
    // Team fire clings to the surface it was lit on: a block of Steve's or a brush.
    auto it = fire_.find(pos);
    if (it == fire_.end() || it->second.attach < 0) return false;
    const BlockPos n = pos.relative(static_cast<Direction>(it->second.attach));
    return !getBlockState(n).isAir() || hooks_.cellInsideWorldGeometry(n);
}

bool SteveWorld::fireCanSurvive(const BlockPos& pos) const {
    // FireBlock.canSurvive: sturdy floor below, or something flammable beside it.
    return canSupportRigidBlock(pos.below()) || isValidFireLocation(pos) || attachedSurfaceSolid(pos);
}

bool SteveWorld::isValidFireLocation(const BlockPos& pos) const {
    for (Direction d : kAllDirections) {
        if (getBlockState(pos.relative(d)).isFlammable()) return true;
    }
    return false;
}

int SteveWorld::getFireOdds(const BlockPos& pos) const {
    // Vanilla reads flame odds here. (This Forge build's patch reads burn odds
    // instead; Minecraft's own behaviour is kept.)
    if (!getBlockState(pos).isAir() || hasFire(pos) || hooks_.cellInsideWorldGeometry(pos)) return 0;
    int odds = 0;
    for (Direction d : kAllDirections) odds = std::max(odds, getBlockState(pos.relative(d)).flameOdds());
    return odds;
}

void SteveWorld::tryCatchFire(const BlockPos& pos, int chance, int age, const BlockOwner& fireOwner) {
    // FireBlock.tryCatchFire: maybe burn the neighbour, sometimes leaving fire behind.
    const BlockState s = getBlockState(pos);
    if (random_.nextInt(chance) < s.burnOdds()) {
        const BlockOwner owner = ownerOf(pos);
        if (random_.nextInt(age + 10) < 5) {
            const int j = std::min(age + random_.nextInt(5) / 4, 15);
            removeBlock(pos);
            emit(WorldEventType::BlockDestroyed, pos, s);
            setFire(pos, j, fireOwner);
        } else {
            removeBlock(pos);
            emit(WorldEventType::BlockDestroyed, pos, s);
        }
        if (s.is(BlockType::Tnt)) tntCatchFire(pos, owner);  // BlockState.catchFire
    }
}

void SteveWorld::fireTick(const BlockPos& pos) {
    // FireBlock.tick
    if (!fireCanSurvive(pos)) {
        removeFire(pos);
        return;
    }
    const int i = fireAge(pos);
    const BlockOwner owner = fireOwner(pos);  // a copy: setFire below may rehash fire_
    const int j = std::min(15, i + random_.nextInt(3) / 2);
    if (i != j) fire_[pos].age = j;

    scheduleTick(pos, TickKind::Fire, kFireTickDelay + random_.nextInt(10));
    if (!isValidFireLocation(pos)) {
        if (!(canSupportRigidBlock(pos.below()) || attachedSurfaceSolid(pos)) || i > 3) removeFire(pos);
        return;
    }
    if (i == 15 && random_.nextInt(4) == 0 && !getBlockState(pos.below()).isFlammable()) {
        removeFire(pos);
        return;
    }

    tryCatchFire(pos.relative(Direction::East), 300, i, owner);
    tryCatchFire(pos.relative(Direction::West), 300, i, owner);
    tryCatchFire(pos.below(), 250, i, owner);
    tryCatchFire(pos.above(), 250, i, owner);
    tryCatchFire(pos.relative(Direction::North), 300, i, owner);
    tryCatchFire(pos.relative(Direction::South), 300, i, owner);

    for (int l = -1; l <= 1; ++l)
        for (int i1 = -1; i1 <= 1; ++i1)
            for (int j1 = -1; j1 <= 4; ++j1) {
                if (l == 0 && j1 == 0 && i1 == 0) continue;
                int k1 = 100;
                if (j1 > 1) k1 += (j1 - 1) * 100;
                const BlockPos p{pos.x + l, pos.y + j1, pos.z + i1};
                const int l1 = getFireOdds(p);
                if (l1 <= 0) continue;
                const int i2 = (l1 + 40 + kDifficultyId * 7) / (i + 30);
                if (i2 > 0 && random_.nextInt(k1) <= i2) {
                    const int j2 = std::min(15, i + random_.nextInt(5) / 4);
                    setFire(p, j2, owner);
                }
            }
}

}  // namespace steve
