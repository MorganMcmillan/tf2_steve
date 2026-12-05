// TNTBlock, TNTEntity and Explosion (1.14.4).
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#include "steve/raycast.h"
#include "steve/world.h"

namespace steve {

namespace {
constexpr float kPi = 3.14159265358979323846f;
int floorInt(double v) { return static_cast<int>(std::floor(v)); }
}  // namespace

// TNTBlock.catchFire -> TNTBlock.explode: spawn primed TNT at the block.
void SteveWorld::tntCatchFire(const BlockPos& pos, const BlockOwner& owner, int primerTeam) {
    primeTnt(pos, owner).visualTeam = primerTeam;
    emit(WorldEventType::TntPrimed, pos, BlockState::tnt());
}

PrimedTnt& SteveWorld::primeTnt(const BlockPos& pos, const BlockOwner& owner, int fuse) {
    // TNTEntity(World, x, y, z, owner): centred, with a small random hop.
    PrimedTnt t;
    t.id = nextEntityId_++;
    t.pos = {static_cast<double>(static_cast<float>(pos.x) + 0.5f), static_cast<double>(pos.y),
             static_cast<double>(static_cast<float>(pos.z) + 0.5f)};
    const double angle = random_.nextDouble() * static_cast<double>(kPi * 2.0f);
    t.delta = {-std::sin(angle) * 0.02, static_cast<double>(0.2f), -std::cos(angle) * 0.02};
    t.fuse = fuse;
    t.owner = owner;
    // The TNT block may have sunk up to half a block into a brush. A Minecraft
    // entity never starts inside a solid, so lift it out; otherwise it can't
    // move and its explosion centre would sit inside the brush.
    t.pos = t.pos + hooks_.worldPushOut(t.box(), 0.55);
    tnt_.push_back(t);
    return tnt_.back();
}

void SteveWorld::tickTnt() {
    // Explosions spawn new TNT, so iterate by index over a snapshot size.
    const size_t count = tnt_.size();
    for (size_t i = 0; i < count; ++i) {
        // TNTEntity.tick
        PrimedTnt& t = tnt_[i];
        if (t.removed) continue;
        t.delta.y += -0.04;
        const Vec3d want = t.delta;
        const Vec3d moved = collide(t.box(), want);
        t.pos = t.pos + moved;
        // Entity.move: on a horizontal hit that axis' velocity is zeroed.
        if (moved.x != want.x) t.delta.x = 0;
        if (moved.z != want.z) t.delta.z = 0;
        t.onGround = moved.y != want.y && want.y < 0;
        if (moved.y != want.y) t.delta.y = 0;  // Block.updateEntityAfterFallOn
        t.delta = t.delta * 0.98;
        if (t.onGround) t.delta = {t.delta.x * 0.7, t.delta.y * -0.5, t.delta.z * 0.7};
        if (--t.fuse <= 0) {
            t.removed = true;
            // TNTEntity.explode: at y + bbHeight / 16, power 4.
            const Vec3d center{t.pos.x, t.pos.y + static_cast<double>(static_cast<float>(PrimedTnt::kHeight) / 16.0f), t.pos.z};
            const BlockOwner owner = t.owner;  // `t` may move when explode() spawns TNT
            explode(center, 4.0f, owner);
        }
    }
    tnt_.erase(std::remove_if(tnt_.begin(), tnt_.end(), [](const PrimedTnt& t) { return t.removed; }), tnt_.end());
}

void SteveWorld::explode(const Vec3d& center, float radius, const BlockOwner& owner, float damageScale, int sourceId) {
    Explosion e;
    e.center = center;
    e.radius = radius;
    e.owner = owner;
    e.damageScale = damageScale;
    e.sourceId = sourceId;
    explosionFindBlocks(e);
    explosionPushEntities(e);
    hooks_.onExplosion(*this, e);
    explosionFinalize(e);
}

void SteveWorld::explosionFindBlocks(Explosion& e) {
    // Explosion.explode, block half: 1352 rays from the surface of a 16^3 cube,
    // each losing strength through air and through blocks by their resistance.
    std::unordered_set<BlockPos, BlockPosHash> set;
    // Cells that overlap a brush, cached for this explosion (hull traces are costly).
    std::unordered_map<BlockPos, bool, BlockPosHash> touchesWorld;
    auto cellTouchesWorld = [&](const BlockPos& pos) {
        auto it = touchesWorld.find(pos);
        if (it == touchesWorld.end()) it = touchesWorld.emplace(pos, hooks_.cellInsideWorldGeometry(pos)).first;
        return it->second;
    };
    for (int j = 0; j < 16; ++j)
        for (int k = 0; k < 16; ++k)
            for (int l = 0; l < 16; ++l) {
                if (!(j == 0 || j == 15 || k == 0 || k == 15 || l == 0 || l == 15)) continue;
                double d0 = static_cast<double>(static_cast<float>(j) / 15.0f * 2.0f - 1.0f);
                double d1 = static_cast<double>(static_cast<float>(k) / 15.0f * 2.0f - 1.0f);
                double d2 = static_cast<double>(static_cast<float>(l) / 15.0f * 2.0f - 1.0f);
                const double d3 = std::sqrt(d0 * d0 + d1 * d1 + d2 * d2);
                d0 /= d3;
                d1 /= d3;
                d2 /= d3;
                float f = e.radius * (0.7f + random_.nextFloat() * 0.6f);
                double x = e.center.x, y = e.center.y, z = e.center.z;
                Vec3d prev{x, y, z};
                for (; f > 0.0f; f -= 0.22500001f) {
                    const BlockPos pos{floorInt(x), floorInt(y), floorInt(z)};
                    // World brushes stop the ray outright: Steve's TNT never
                    // eats through the map, and blocks behind a wall are safe.
                    // Trace the actual path (not the cell): blocks, and the
                    // exploding TNT's own cell, may sink partway into a floor
                    // or wall, and that must not swallow the blast.
                    const Vec3d here{x, y, z};
                    if (cellTouchesWorld(pos) && !(here == prev) && hooks_.worldClip(prev, here)) break;
                    prev = here;
                    const BlockState s = getBlockState(pos);
                    if (!s.isAir()) f -= (s.explosionResistance() + 0.3f) * 0.3f;
                    if (f > 0.0f && !s.isAir()) set.insert(pos);
                    x += d0 * 0.3f;
                    y += d1 * 0.3f;
                    z += d2 * 0.3f;
                }
            }
    e.toBlow.assign(set.begin(), set.end());
    // Deterministic order for finalize (Java's HashSet order isn't meaningful).
    std::sort(e.toBlow.begin(), e.toBlow.end(), [](const BlockPos& a, const BlockPos& b) {
        return a.y != b.y ? a.y < b.y : a.z != b.z ? a.z < b.z : a.x < b.x;
    });
}

float SteveWorld::seenPercent(const Vec3d& center, const AABB& box) const {
    // Explosion.getSeenPercent
    const double d0 = 1.0 / ((box.maxX - box.minX) * 2.0 + 1.0);
    const double d1 = 1.0 / ((box.maxY - box.minY) * 2.0 + 1.0);
    const double d2 = 1.0 / ((box.maxZ - box.minZ) * 2.0 + 1.0);
    const double d3 = (1.0 - std::floor(1.0 / d0) * d0) / 2.0;
    const double d4 = (1.0 - std::floor(1.0 / d2) * d2) / 2.0;
    if (d0 < 0.0 || d1 < 0.0 || d2 < 0.0) return 0.0f;
    int clear = 0, total = 0;
    for (float f = 0.0f; f <= 1.0f; f = static_cast<float>(f + d0))
        for (float f1 = 0.0f; f1 <= 1.0f; f1 = static_cast<float>(f1 + d1))
            for (float f2 = 0.0f; f2 <= 1.0f; f2 = static_cast<float>(f2 + d2)) {
                const double px = box.minX + f * (box.maxX - box.minX);
                const double py = box.minY + f1 * (box.maxY - box.minY);
                const double pz = box.minZ + f2 * (box.maxZ - box.minZ);
                const Vec3d from{px + d3, py, pz + d4};
                if (clip(grid_, from, center).miss && !hooks_.worldClip(from, center)) ++clear;
                ++total;
            }
    return total == 0 ? 0.0f : static_cast<float>(clear) / static_cast<float>(total);
}

ExplosionImpact SteveWorld::explosionImpactOn(const Explosion& e, const AABB& box, double eyeHeight) const {
    // Explosion.explode, entity half, for one entity.
    ExplosionImpact out;
    const float f3 = e.radius * 2.0f;
    const Vec3d feet{(box.minX + box.maxX) / 2, box.minY, (box.minZ + box.maxZ) / 2};
    const double d12 = std::sqrt(static_cast<float>(feet.distanceToSqr(e.center))) / f3;
    if (d12 > 1.0) return out;
    double dx = feet.x - e.center.x, dy = feet.y + eyeHeight - e.center.y, dz = feet.z - e.center.z;
    const double d13 = std::sqrt(static_cast<float>(dx * dx + dy * dy + dz * dz));
    if (d13 == 0.0) return out;
    dx /= d13;
    dy /= d13;
    dz /= d13;
    const double seen = seenPercent(e.center, box);
    const double d10 = (1.0 - d12) * seen;
    out.affected = true;
    out.damage = static_cast<float>(static_cast<int>((d10 * d10 + d10) / 2.0 * 7.0 * f3 + 1.0));
    out.knockback = {dx * d10, dy * d10, dz * d10};
    return out;
}

void SteveWorld::explosionPushEntities(const Explosion& e) {
    // Primed TNT and minecarts get Minecraft's knockback (TNT cannons).
    // TNTEntity has eye height 0.15 (0.98 * 0.15 in EntityType sizing).
    for (PrimedTnt& t : tnt_) {
        if (t.removed) continue;
        const ExplosionImpact hit = explosionImpactOn(e, t.box(), 0.0);
        if (hit.affected) t.delta = t.delta + hit.knockback;
    }
    for (auto& cart : carts_) {
        if (cart->removed) continue;
        const ExplosionImpact hit = explosionImpactOn(e, cart->box(), Minecart::kHeight * 0.85);
        if (hit.affected) cart->delta = cart->delta + hit.knockback;
    }
}

void SteveWorld::explosionFinalize(const Explosion& e) {
    // Explosion.finalizeExplosion: remove blocks; TNT caught in the blast is
    // primed with a short random fuse (TNTBlock.wasExploded).
    hooks_.onEvent(WorldEvent{WorldEventType::Explosion, e.center, BlockPos::containing(e.center), BlockState::air()});
    for (const BlockPos& pos : e.toBlow) {
        const BlockState s = getBlockState(pos);
        if (s.isAir()) continue;
        const BlockOwner owner = ownerOf(pos);
        setBlock(pos, BlockState::air());  // Block.onBlockExploded -> setBlock(AIR, 3)
        emit(WorldEventType::BlockDestroyed, pos, s);
        if (s.is(BlockType::Tnt)) {
            const int life = kTntFuse;
            primeTnt(pos, owner, random_.nextInt(life / 4) + life / 8);
        }
    }
}

}  // namespace steve
