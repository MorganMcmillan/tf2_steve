#include "steve/weapons.h"

#include <algorithm>
#include <cmath>

#include "steve/raycast.h"
#include "steve/world.h"

namespace steve {

namespace {
constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
}

float bowPowerForTime(int ticksDrawn, float speed) {
    float f = static_cast<float>(ticksDrawn) * speed / 20.0f;
    f = (f * f + f * 2.0f) / 3.0f;
    return f > 1.0f ? 1.0f : f;
}

float crossbowChargeForTime(int ticksCharged) {
    const float f = static_cast<float>(ticksCharged) / static_cast<float>(kCrossbowChargeTicks);
    return f > 1.0f ? 1.0f : f;
}

Vec3d arrowLaunchVelocity(float pitchDeg, float yawDeg, float velocity, float inaccuracy, float spreadDeg,
                          const Vec3d& shooterVelocity, bool shooterOnGround, JavaRandom& random) {
    // shootFromRotation: view vector from pitch/yaw.
    Vec3d dir{-std::sin(yawDeg * kDegToRad) * std::cos(pitchDeg * kDegToRad), -std::sin(pitchDeg * kDegToRad),
              std::cos(yawDeg * kDegToRad) * std::cos(pitchDeg * kDegToRad)};
    if (spreadDeg != 0.0f) {
        // CrossbowItem.shootProjectile: rotate the view vector about the
        // shooter's up vector (Entity.getUpVector = view rotated pitch - 90).
        const float upPitch = (pitchDeg - 90.0f) * kDegToRad;
        const Vec3d up{-std::sin(yawDeg * kDegToRad) * std::cos(upPitch), -std::sin(upPitch),
                       std::cos(yawDeg * kDegToRad) * std::cos(upPitch)};
        // Rodrigues rotation (Quaternion(axis, degrees) applied to a Vector3f).
        const double a = spreadDeg * kDegToRad;
        const double c = std::cos(a), s = std::sin(a);
        const double dot = up.x * dir.x + up.y * dir.y + up.z * dir.z;
        const Vec3d cross{up.y * dir.z - up.z * dir.y, up.z * dir.x - up.x * dir.z, up.x * dir.y - up.y * dir.x};
        dir = dir * c + cross * s + up * (dot * (1 - c));
    }
    // AbstractArrowEntity.shoot: normalise, add gaussian spread, scale.
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1.0E-4) dir = {0, 0, 0};
    else dir = dir * (1.0 / len);
    const double gx = random.nextGaussian() * static_cast<double>(0.0075f) * inaccuracy;
    const double gy = random.nextGaussian() * static_cast<double>(0.0075f) * inaccuracy;
    const double gz = random.nextGaussian() * static_cast<double>(0.0075f) * inaccuracy;
    Vec3d v = Vec3d{dir.x + gx, dir.y + gy, dir.z + gz} * velocity;
    v = v + Vec3d{shooterVelocity.x, shooterOnGround ? 0.0 : shooterVelocity.y, shooterVelocity.z};
    return v;
}

int arrowDamage(double speed, double baseDamage, bool crit, JavaRandom& random) {
    const float f = static_cast<float>(speed);
    int i = static_cast<int>(std::ceil(std::max(static_cast<double>(f) * baseDamage, 0.0)));
    if (crit) i += random.nextInt(i / 2 + 2);
    return i;
}

Optional<ArrowState> bowShoot(int ticksDrawn, float pitchDeg, float yawDeg, const Vec3d& eyePos,
                              const Vec3d& shooterVelocity, bool shooterOnGround, int ownerId, JavaRandom& random) {
    const float power = bowPowerForTime(ticksDrawn);
    if (!bowCanFire(power)) return Optional<ArrowState>();
    ArrowState arrow;
    arrow.pos = eyePos;
    // BowItem passes inaccuracy 1.0 and no spread.
    arrow.delta = arrowLaunchVelocity(pitchDeg, yawDeg, bowVelocity(power), 1.0f, 0.0f, shooterVelocity,
                                      shooterOnGround, random);
    arrow.baseDamage = kBowArrowBaseDamage;
    arrow.crit = bowIsCrit(power);
    arrow.ownerId = ownerId;
    return arrow;
}

float attackStrengthScale(int ticksSinceLastSwing, float attackSpeed, float adjustTicks) {
    // getCurrentItemAttackStrengthDelay = 1 / attackSpeed * 20
    const float delay = 1.0f / attackSpeed * 20.0f;
    const float v = (static_cast<float>(ticksSinceLastSwing) + adjustTicks) / delay;
    return v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
}

bool isMeleeJumpCrit(const MeleeState& s, float minAirSeconds) {
    const bool airOk = minAirSeconds < 0.0f || (!s.onGround && s.airSeconds >= minAirSeconds);  // negative: crit anywhere
    return s.attackStrength > 0.9f && airOk && !s.onLadder && !s.inWater &&
           !s.isPassenger && !s.sprinting;
}

// AbstractArrowEntity.tick (flight and impact; pickup, piercing and
// in-ground despawn timers are left to the engine).
ArrowTickResult SteveWorld::tickArrow(ArrowState& arrow) {
    ArrowTickResult result;
    if (arrow.inGround) {
        // Stuck arrows fall out when the block they're in disappears. (The arrow itself sits in the air
        // cell in front of the block, so its own cell is not the test.)
        if (arrow.stuckInBlock && getBlockState(arrow.stuckBlock).isAir()) {
            arrow.inGround = false;
            arrow.delta = {arrow.delta.x * (random_.nextFloat() * 0.2f), arrow.delta.y * (random_.nextFloat() * 0.2f),
                           arrow.delta.z * (random_.nextFloat() * 0.2f)};
        }
        return result;
    }

    const ProjectileTickResult hit = traceProjectile(arrow.pos, arrow.delta, arrow.ownerId);
    if (hit.kind == ArrowTickResult::Kind::HitPlayer) {
        const double speed = std::sqrt(arrow.delta.x * arrow.delta.x + arrow.delta.y * arrow.delta.y + arrow.delta.z * arrow.delta.z);
        result = hit;
        result.damage = arrowDamage(speed, arrow.baseDamage, arrow.crit, random_);
        return result;  // the engine removes the arrow (no piercing)
    }
    const bool hitBlock = hit.kind == ArrowTickResult::Kind::HitBlock;
    const bool hitWorld = hit.kind == ArrowTickResult::Kind::HitWorld;
    if (hitBlock || hitWorld) {
        // Stick exactly where the trace hit the surface (as a Huntsman arrow does).
        const Vec3d hitPos = hit.location;
        arrow.delta = hitPos - arrow.pos;
        arrow.pos = hitPos;
        arrow.inGround = true;
        arrow.crit = false;
        arrow.stuckInBlock = hitBlock;
        arrow.stuckBlock = hit.block;
        result.location = hitPos;
        if (hitBlock) {
            result.kind = ArrowTickResult::Kind::HitBlock;
            result.block = hit.block;
            // TNTBlock.onProjectileHit: a burning arrow lights TNT.
            if (arrow.onFire && getBlockState(hit.block).is(BlockType::Tnt)) {
                const BlockOwner owner = ownerOf(hit.block);
                tntCatchFire(hit.block, owner);
                removeBlock(hit.block);
            }
        } else {
            result.kind = ArrowTickResult::Kind::HitWorld;
        }
        return result;
    }

    // Free flight: move, then drag 0.99 and gravity 0.05.
    arrow.pos = arrow.pos + arrow.delta;
    arrow.delta = arrow.delta * static_cast<double>(0.99f);
    arrow.delta.y -= static_cast<double>(0.05f);
    result.location = arrow.pos;
    return result;
}

ProjectileTickResult SteveWorld::traceProjectile(const Vec3d& from, const Vec3d& delta, int ownerId) const {
    ProjectileTickResult result;
    Vec3d to = from + delta;

    // World.clip (COLLIDER): Steve's blocks, then brushes; nearest wins.
    const BlockHitResult gridHit = clip(grid_, from, to, BlockMode::Collider);
    const Optional<WorldTraceHit> worldHit = hooks_.worldClip(from, to);
    bool hitBlock = !gridHit.miss;
    bool hitWorld = worldHit.has_value();
    if (hitBlock && hitWorld) {
        if (from.distanceToSqr(worldHit->location) < from.distanceToSqr(gridHit.location)) hitBlock = false;
        else hitWorld = false;
    }
    if (hitBlock) to = gridHit.location;
    if (hitWorld) to = worldHit->location;

    // findHitEntity / ProjectileHelper.rayTrace: players along the (possibly shortened) segment.
    const Optional<PlayerTraceHit> playerHit = hooks_.playerClip(from, to, ownerId);
    if (playerHit) {
        result.kind = ProjectileTickResult::Kind::HitPlayer;
        result.location = playerHit->location;
        result.playerId = playerHit->playerId;
        return result;
    }
    if (hitBlock) {
        result.kind = ProjectileTickResult::Kind::HitBlock;
        result.location = gridHit.location;
        result.block = gridHit.blockPos;
    } else if (hitWorld) {
        result.kind = ProjectileTickResult::Kind::HitWorld;
        result.location = worldHit->location;
    } else {
        result.location = to;
    }
    return result;
}

// ThrowableEntity.tick + EnderPearlEntity.onHit (the hit point is where the thrower lands).
ProjectileTickResult SteveWorld::tickPearl(PearlState& pearl) {
    ProjectileTickResult result = traceProjectile(pearl.pos, pearl.delta, pearl.ownerId);
    if (result.kind != ProjectileTickResult::Kind::Flying) return result;
    // Free flight: move, then drag 0.99 and gravity 0.03 (ThrowableEntity.getGravity).
    pearl.pos = pearl.pos + pearl.delta;
    pearl.delta = pearl.delta * static_cast<double>(0.99f);
    pearl.delta.y -= static_cast<double>(kPearlGravity);
    result.location = pearl.pos;
    return result;
}

// DamagingProjectileEntity.tick + FireballEntity.onHit.
ProjectileTickResult SteveWorld::tickFireball(FireballState& fireball) {
    ProjectileTickResult result = traceProjectile(fireball.pos, fireball.delta, fireball.ownerId);
    if (result.kind == ProjectileTickResult::Kind::HitPlayer) result.damage = kFireballImpactDamage;
    if (result.kind != ProjectileTickResult::Kind::Flying) return result;
    // Free flight: move, then accelerate by power with inertia 0.95; no gravity.
    fireball.pos = fireball.pos + fireball.delta;
    fireball.delta = (fireball.delta + fireball.power) * static_cast<double>(fireball.inertia);
    result.location = fireball.pos;
    return result;
}

Vec3d pearlLaunchVelocity(float pitchDeg, float yawDeg, const Vec3d& shooterVelocity, bool shooterOnGround,
                          JavaRandom& random) {
    return arrowLaunchVelocity(pitchDeg, yawDeg, kPearlVelocity, kPearlInaccuracy, 0.0f, shooterVelocity,
                               shooterOnGround, random);
}

FireballState fireballLaunch(float pitchDeg, float yawDeg, const Vec3d& eyePos, int ownerId, const BlockOwner& owner) {
    const Vec3d dir = lookVector(pitchDeg, yawDeg);
    FireballState f;
    f.pos = eyePos + dir * kFireballSpawnDistance;
    f.delta = {0, 0, 0};
    f.power = dir * kFireballAcceleration;
    f.ownerId = ownerId;
    f.owner = owner;
    return f;
}

FireballState mobFireballLaunch(const Vec3d& from, const Vec3d& toward, int ownerId, const BlockOwner& owner,
                                JavaRandom& random) {
    // DamagingProjectileEntity(type, shooter, x, y, z, world): the direction scattered by gaussian * 0.4 on each
    // axis, then normalised to an acceleration of 0.1. It starts at rest.
    Vec3d dir{toward.x + random.nextGaussian() * 0.4, toward.y + random.nextGaussian() * 0.4,
              toward.z + random.nextGaussian() * 0.4};
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    FireballState f;
    f.pos = from;
    f.delta = {0, 0, 0};
    f.power = len > 1.0E-6 ? dir * (kFireballAcceleration / len) : Vec3d{0, 0, 0};
    f.ownerId = ownerId;
    f.owner = owner;
    return f;
}

float maceSmashBonus(float fall) {
    if (!maceCanSmash(fall)) return 0.0f;
    if (fall <= 3.0f) return 4.0f * fall;
    if (fall <= 8.0f) return 12.0f + 2.0f * (fall - 3.0f);
    return 22.0f + (fall - 8.0f);
}

float maceKnockback(float distance, float fall) {
    const float power = (kMaceKnockbackRadius - distance) * kMaceKnockbackPower * (fall > kMaceHeavyFallThreshold ? 2.0f : 1.0f);
    return power > 0.0f ? power : 0.0f;
}

float windKnockback(float distance, float radius, float multiplier) {
    const float k = 1.0f - distance / (2.0f * radius);
    return k > 0.0f ? k * multiplier : 0.0f;
}

FireballState windChargeLaunch(float pitchDeg, float yawDeg, const Vec3d& eyePos, const Vec3d& shooterVelocity,
                               bool shooterOnGround, int ownerId, const BlockOwner& owner, JavaRandom& random) {
    FireballState f;
    f.pos = eyePos;
    f.delta = arrowLaunchVelocity(pitchDeg, yawDeg, kWindChargeVelocity, kWindChargeInaccuracy, 0.0f, shooterVelocity,
                                  shooterOnGround, random);
    f.power = {0, 0, 0};
    f.inertia = 1.0f;
    f.ownerId = ownerId;
    f.owner = owner;
    return f;
}

void fireballRedirect(FireballState& fireball, const Vec3d& dir, int newOwnerId, const BlockOwner& newOwner) {
    const double len = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
    if (len < 1.0E-6) return;
    const Vec3d unit = dir * (1.0 / len);
    const double speed = std::sqrt(fireball.delta.x * fireball.delta.x + fireball.delta.y * fireball.delta.y +
                                   fireball.delta.z * fireball.delta.z);
    fireball.delta = unit * speed;
    fireball.power = unit * kFireballAcceleration;
    fireball.ownerId = newOwnerId;
    fireball.owner = newOwner;
}

Vec3d lookVector(float pitchDeg, float yawDeg) {
    return {-std::sin(yawDeg * kDegToRad) * std::cos(pitchDeg * kDegToRad), -std::sin(pitchDeg * kDegToRad),
            std::cos(yawDeg * kDegToRad) * std::cos(pitchDeg * kDegToRad)};
}

float miningProgressPerTick(BlockState state) {
    const float hardness = state.hardness();
    if (hardness <= 0.0f) return 1.0f;  // instabreak
    float speed = 1.0f;                 // bare hand
    if (!state.is(BlockType::Rail) && !state.is(BlockType::Ladder)) speed = 5.0f;  // shears (the new blocks are mined as fast as wool, per HP)
    else if (state.is(BlockType::Rail)) speed = 6.0f;    // iron pickaxe
    // canHarvest: none of Steve's blocks need a tool, so the divisor is 30.
    return speed / hardness / 30.0f;
}

int miningTicks(BlockState state) {
    const float p = miningProgressPerTick(state);
    if (p >= 1.0f) return 1;
    int ticks = 1;
    while (p * static_cast<float>(ticks) < 1.0f) ++ticks;
    return ticks;
}

}  // namespace steve
