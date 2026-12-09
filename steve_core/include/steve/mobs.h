// Hostile mobs spawned by Steve's spawn eggs, ported from Minecraft 1.14.4.
//
// This file holds the parts that don't depend on the engine: each mob's
// attributes (registerAttributes, EntityType sizes), the speed maths of
// LivingEntity.travel, the AI goals' timers (MeleeAttackGoal,
// ZombieAttackGoal, ...), the arm swing, and the models and their animation
// (BipedModel, AbstractZombieModel, LivingRenderer). Pathfinding, targeting
// and damage live in the game (TF2's nav mesh and NextBot); the game calls
// into these once per Minecraft tick (20 Hz).
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "steve/block_state.h"
#include "steve/meshing.h"
#include "steve/direction.h"
#include "steve/java_random.h"

namespace steve {

// The mobs with a spawn egg or summon come first: Count of them (the egg cooldowns, the hotbar and the egg grid are
// sized by it). The chicken is only ever a chicken jockey's mount, so it follows them (Total counts it too).
enum class MobType : uint8_t { Zombie, Skeleton, WitherSkeleton, Creeper, Vindicator, Ravager, Ghast, Wither, Count, Chicken = Count, Total };

// The ghast and the wither fly: no pathfinding, they steer themselves (GhastEntity.MoveHelperController,
// WitherEntity.aiStep) and the game moves them with collision.
inline bool mobFlies(MobType type) { return type == MobType::Ghast || type == MobType::Wither; }

struct MobStats {
    const char* name;          // EntityType id, e.g. "zombie"
    float maxHealth;           // MAX_HEALTH, half-hearts
    float attackDamage;        // ATTACK_DAMAGE, half-hearts (Normal difficulty)
    float movementSpeed;       // MOVEMENT_SPEED attribute
    float followRange;         // FOLLOW_RANGE, blocks
    float armor;               // ARMOR
    float width, height;       // EntityType size, blocks
    float eyeHeight;           // getStandingEyeHeight, blocks
    float renderScale;         // the renderer's preRenderCallback scale (1 = none)
    uint32_t eggColor1;        // SpawnEggItem colours (Items.java): base and spots
    uint32_t eggColor2;
    float targetSpeed;         // MOVEMENT_SPEED while it has a target (the ravager speeds up; others don't)
    float stepHeight;          // Entity.maxUpStep, blocks
    float maxHeadYaw;          // MobEntity.getMaxHeadYRot: how far the head turns from the body, degrees
    float attackKnockback;     // ATTACK_KNOCKBACK: extra knockback on a hit (doHurtTarget adds half of it)
    float reachWidth;          // the width MeleeAttackGoal.getAttackReachSqr uses (the ravager's is 0.1 less)
    float chaseModifier;       // the attack goal's speed modifier (the wither skeleton's melee goal: 1.2)
};
const MobStats& mobStats(MobType type);

// LivingEntity.travel on a default block (slipperiness 0.6): a mob walking with
// MoveControl's speed (attribute * the goal's speed modifier) settles at
// speed^2 * (0.216 / 0.6^3) / (1 - 0.6 * 0.91) blocks per tick.
float mobGroundSpeed(float movementSpeedAttribute, float speedModifier);

// TF2 health and damage for Minecraft values, scaled like Steve's hearts: Steve's
// TF2 maximum health is worth 20 half-hearts (hud.h fromTf2Health).
float mobTf2Scale(int steveMaxHealth);

// MeleeAttackGoal.getAttackReachSqr: (2 * width)^2 + the target's width.
double meleeReachSqr(float mobWidth, float targetWidth);
// The same for a mob (its stats' reachWidth).
inline double mobMeleeReachSqr(MobType type, float targetWidth) { return meleeReachSqr(mobStats(type).reachWidth, targetWidth); }

// The knockback a mob's hit gives (LivingEntity.knockback strength): 0.4 from being hurt, plus
// half the attacker's ATTACK_KNOCKBACK (MobEntity.doHurtTarget). Blocks per tick, horizontally;
// the target is also thrown up by min(0.4, strength) (it's assumed to be on the ground).
float mobHitKnockback(MobType type);

// CombatRules.getDamageAfterAbsorb with no toughness: damage in half-hearts after the mob's armor.
float damageAfterArmor(float damage, float armor);

// LivingEntity.swing / updateSwingTime: a 6-tick swing that drives attackAnim.
struct SwingState {
    int swingTime = 0;
    bool swinging = false;
    float attackAnim = 0, oAttackAnim = 0;
    void swing();
    void tick();
    // LivingEntity.getAttackAnim, between ticks.
    float attackAnimAt(float partialTick) const;
};

// MeleeAttackGoal plus ZombieAttackGoal's raised arms, while the mob has a target.
struct MeleeBrain {
    int attackTime = 0;     // ticks until it can hit again (attackInterval 20)
    int raiseArmTicks = 0;  // ZombieAttackGoal
    bool active = false;
    bool aggressive = false;  // MobEntity.isAggressive: zombies hold their arms up
    void start();
    void stop();
    // One tick with a target at distSqr (to the target's feet, like distanceToSqr(x, minY, z)).
    // Returns true when the mob hits this tick (the game then swings and deals the damage).
    bool tick(double distSqr, double reachSqr, bool zombieArms);
};

// RavagerEntity's timers. A bite (doHurtTarget) holds it still for 10 ticks with its jaws open;
// a bite blocked by a shield stuns it half the time (40 ticks, head down and shaking), and when
// the stun wears off it roars (20 ticks): at the 10th tick everything within 4 blocks of its box
// takes 6 damage and is thrown back hard (strongKnockback).
struct RavagerBrain {
    int attackTick = 0;
    int stunnedTick = 0;
    int roarTick = 0;
    static constexpr int kAttackTicks = 10, kStunTicks = 40, kRoarTicks = 20, kRoarAt = 10;
    static constexpr float kRoarDamage = 6.0f;  // half-hearts
    static constexpr float kRoarRange = 4.0f;   // blocks around its bounding box
    // AttackGoal hit: the bite.
    void bite() { attackTick = kAttackTicks; }
    // blockedByShield, when its roar isn't already going. `stunRoll` is random.nextDouble():
    // below 0.5 it's stunned (returns true); otherwise the blocker gets strongKnockback.
    bool blocked(double stunRoll);
    // aiStep, once a tick while alive. Returns true on the tick it roars.
    bool tick();
    // isImmobile: no walking while biting, stunned or roaring.
    bool immobile() const { return attackTick > 0 || stunnedTick > 0 || roarTick > 0; }
    // canSee: it can't see (or pick) targets while stunned or roaring.
    bool blind() const { return stunnedTick > 0 || roarTick > 0; }
};
// RavagerEntity.strongKnockback: the push given to something at (dx, dz) blocks from the ravager's
// feet, in blocks per tick: 4 / max(dx^2 + dz^2, 0.001) along (dx, dz), and 0.2 up.
Vec3d ravagerStrongKnockback(double dx, double dz);

// RangedBowAttackGoal, as AbstractSkeletonEntity sets it up on Normal (a 20-tick draw, then 40 ticks before
// the next) at targets within 15 blocks it has seen for a second, strafing round them meanwhile. Steve
// balance: it all runs 3 times as fast (weapons.h kMobBowDrawSpeedMultiplier), a full
// draw in 7 ticks and 13 between shots: one a second.
struct BowBrain {
    int attackTime = -1;
    int seeTime = 0;
    int strafingTime = -1;
    bool strafingClockwise = false;
    bool strafingBackwards = false;
    int useTicks = -1;  // LivingEntity.getTicksUsingItem while drawing the bow, else -1
    static constexpr int kDrawTicks = 7;         // vanilla 20 / 3, rounded up to a full draw
    static constexpr int kAttackInterval = 13;   // vanilla 40 on Normal / 3
    static constexpr float kAttackRadius = 15.0f;
    struct Result {
        bool moveToTarget = false;     // path to the target; otherwise stand still (or strafe)
        bool strafe = false;           // MoveControl.strafe with these inputs (forward, right), each +-0.5
        float strafeForward = 0.0f;
        float strafeRight = 0.0f;
        bool shoot = false;            // performRangedAttack this tick
        float power = 0.0f;            // BowItem.getPowerForTime of the draw
    };
    // One tick with a target `distSqr` away (to its feet: distanceToSqr(x, minY, z)), seen or not.
    // rollA and rollB are random.nextFloat() for the strafing changes.
    // attackInterval: ticks between a shot and the next draw.
    Result tick(double distSqr, bool canSee, float rollA, float rollB, int attackInterval = kAttackInterval);
    // The goal stops (no target): put the bow down.
    void stop();
};
// BowItem.getPowerForTime at the skeleton's draw speed (weapons.h kMobBowDrawSpeedMultiplier).
float mobBowPowerForTime(int ticksDrawn);
// AbstractSkeletonEntity.performRangedAttack: the arrow's velocity in blocks per tick from `from` (the
// skeleton's eye less 0.1, where ProjectileHelper.getMobArrow puts it), aimed a third of the way up the
// target and higher the further it is; shoot(..., 1.6, inaccuracy 14 - Normal 2 * 4 = 6).
Vec3d skeletonArrowVelocity(const Vec3d& from, const Vec3d& targetFeet, double targetHeight, JavaRandom& random);
// AbstractArrowEntity.setEnchantmentEffectsFromEntity: power * 2 + gaussian * 0.25 + Normal's 2 * 0.11.
double skeletonArrowBaseDamage(float power, JavaRandom& random);

// CreeperEntity's fuse and CreeperSwellGoal: within 3 blocks of a target it stops and starts to swell;
// the fuse runs back down if the target gets 7 blocks away or out of sight; at 30 it explodes (radius 3,
// breaking blocks) and is gone.
struct CreeperBrain {
    int swell = 0;
    int oldSwell = 0;
    int swellDir = -1;
    bool swelling = false;  // the swell goal is running: it stands still
    static constexpr int kMaxSwell = 30;
    static constexpr float kExplosionRadius = 3.0f;
    struct Result {
        bool primed = false;   // CREEPER_PRIMED: the fuse just started
        bool explode = false;  // explodeCreeper
    };
    // CreeperEntity.tick, then the goal. distSqr is to the target's position (distanceToSqr(entity)).
    // speed: fuse ticks per game tick (1 = vanilla).
    Result tick(bool hasTarget, double distSqr, bool canSee, int speed = 1);
    // getSwelling: 0..1 (and a little over) through the fuse, between ticks.
    float swellingAt(float partialTick) const;
};
// CreeperRenderer.scale: the swelling creeper's horizontal and vertical stretch.
void creeperSwellScale(float swelling, float& horizontal, float& vertical);
// CreeperRenderer.getOverlayColor: the white flash's strength (0..1), blinking as the fuse runs.
float creeperFlashAlpha(float swelling);

// --- Ghast ---
// FlyingEntity.travel: in the air, velocity *= 0.91 each tick (no gravity).
constexpr double kFlyingFriction = 0.91;
// FireballAttackGoal: with a target within 64 blocks in sight it charges for 20 ticks (the warning cry at
// 10, the open-mouthed face from 11), shoots, and waits 40 ticks; out of sight the charge runs back down.
struct GhastAttack {
    int chargeTime = 0;
    bool charging() const { return chargeTime > 10; }
    struct Result {
        bool warn = false;   // GHAST_WARN (level event 1015)
        bool shoot = false;  // GHAST_SHOOT and the fireball
    };
    // One tick with a target (distSqr between their positions) or without (the goal stops).
    // rate: charge ticks per game tick (1 = vanilla).
    Result tick(bool hasTarget, double distSqr, bool canSee, int rate = 1);
};
// RandomFlyGoal + MoveHelperController: it picks a spot within 16 blocks on each axis whenever it has none,
// is there (within 1 block) or is over 60 blocks off, and every 2-6 ticks pushes 0.1 blocks/tick toward it,
// if its box can get there in a straight line (canReach(dir, blocks)); if not, it gives up on that spot.
struct GhastFlight {
    Vec3d wanted{0, 0, 0};
    bool moving = false;
    int floatDuration = 0;
    template <class CanReach>
    Vec3d tick(const Vec3d& pos, JavaRandom& random, CanReach&& canReach) {
        bool newSpot = !moving;
        if (moving) {
            const double dx = wanted.x - pos.x, dy = wanted.y - pos.y, dz = wanted.z - pos.z;
            const double d = dx * dx + dy * dy + dz * dz;
            newSpot = d < 1.0 || d > 3600.0;
        }
        if (newSpot) {
            const double x = pos.x + (random.nextFloat() * 2.0f - 1.0f) * 16.0f;
            const double y = pos.y + (random.nextFloat() * 2.0f - 1.0f) * 16.0f;
            const double z = pos.z + (random.nextFloat() * 2.0f - 1.0f) * 16.0f;
            wanted = Vec3d{x, y, z};
            moving = true;
        }
        Vec3d impulse{0, 0, 0};
        if (moving && floatDuration-- <= 0) {
            floatDuration += random.nextInt(5) + 2;
            Vec3d d{wanted.x - pos.x, wanted.y - pos.y, wanted.z - pos.z};
            const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (len > 1.0E-6) d = d * (1.0 / len);
            if (canReach(d, static_cast<int>(std::ceil(len)))) impulse = d * 0.1;
            else moving = false;
        }
        return impulse;
    }
};
// FireballAttackGoal's shot: from 4 blocks ahead of the ghast (its yaw, Minecraft degrees) at half its height
// plus 0.5, toward the middle of the target. `feet` is the ghast's position.
void ghastFireballAim(const Vec3d& feet, float yawDeg, const Vec3d& targetFeet, double targetHeight, Vec3d& from,
                      Vec3d& toward);

// --- Wither ---
// WitherEntity: it spawns invulnerable for 220 ticks, growing and healing 10 every 10 ticks from a third of its
// health, then explodes (radius 7). Its main head fires a skull at its target every 40 ticks (RangedAttackGoal
// within 20 blocks, once it's in sight); each side head picks its own target within 20 blocks and fires every
// 40-60 ticks, or a "dangerous" skull at a random spot when it has been idle a while. When hurt it breaks the
// blocks around it a second later; it heals 1 every second; below half health it's shielded ("powered").
struct WitherBrain {
    int invulnerableTicks = kSpawnTicks;
    int tickCount = 0;
    int nextHeadUpdate[2] = {0, 0};
    int idleHeadUpdates[2] = {0, 0};
    int destroyBlocksTick = 0;
    int attackTime = -1;
    int seeTime = 0;
    static constexpr int kSpawnTicks = 220;
    static constexpr float kSpawnExplosionRadius = 7.0f;
    static constexpr float kSkullExplosionRadius = 1.0f;
    static constexpr float kSkullDamage = 8.0f;   // WitherSkullEntity.onHit, half-hearts
    static constexpr float kSkullKillHeal = 5.0f; // the wither heals when a skull kills
    static constexpr int kAttackInterval = 40;
    static constexpr float kAttackRadius = 20.0f;
    bool invulnerable() const { return invulnerableTicks > 0; }
    struct Result {
        bool spawnBlast = false;   // the 7-block explosion as it finishes spawning (and WITHER_SPAWN)
        float heal = 0.0f;         // half-hearts to heal this tick
        bool destroyBlocks = false;// break the blocks around it (3x4x3 from its feet)
        bool mainShot = false;     // the main head fires at its target
    };
    // customServerAiStep and the main head's RangedAttackGoal. distSqr is to the target's feet.
    Result tick(bool hasTarget, double distSqr, bool canSee);
    // WitherEntity.hurt (while not invulnerable): the blocks around it go in 20 ticks; the side heads hurry.
    void hurt();
    // One side head (0 or 1) this tick. `hasTarget`: it has one; `targetUsable`: alive, within 30 blocks and
    // in sight. Fills what the head does; the game finds a new target when `pickTarget`.
    struct HeadAction {
        bool idleShot = false;    // a dangerous skull at a random spot within 10 (5 up or down) blocks
        bool shoot = false;       // fire at its target
        bool dropTarget = false;  // forget it
        bool pickTarget = false;  // look for one
    };
    HeadAction headTick(int head, bool hasTarget, bool targetUsable, JavaRandom& random);
};
// WitherEntity.getHeadX/Y/Z: head 0 sits on top (3 blocks up), heads 1 and 2 to the sides (2.2 up, 1.3 out).
Vec3d witherHeadPos(int head, const Vec3d& feet, float bodyYawDeg);

// A head hitbox in the body frame (blocks): out in front, to the side, up from the feet, and half its size each way.
struct MobHeadBox {
    double fwd, side, up, halfFwd, halfSide, halfUp;
};
// The heads of a mob, from its model (a ghast has none, a wither three). Returns how many.
int mobHeadBoxes(MobType type, bool baby, MobHeadBox out[3]);
// Whether a point (grid space) is in one of its heads, with `margin` blocks to spare.
bool mobHeadHit(MobType type, bool baby, const Vec3d& feet, float bodyYawDeg, const Vec3d& point, double margin);
// How far from its centre a head reaches sideways (a wither's outer heads stick out past its hitbox).
double mobHeadReach(MobType type);
// WitherEntity.aiStep's steering: with a target it climbs while below it (or below 5 blocks above it while
// unshielded), and closes in horizontally until within 3 blocks. Returns the new velocity (blocks/tick).
Vec3d witherSteer(const Vec3d& velocity, const Vec3d& feet, bool hasTarget, const Vec3d& targetFeet, bool powered);
// LivingEntity.travel for the wither after it has moved: gravity, then drag (0.91 across, 0.98 up and down; on
// the ground, the block's 0.6 slipperiness too).
Vec3d witherDrag(const Vec3d& velocity, bool onGround);
// WitherEntity.rotlerp: turn `from` toward `to` by at most `maxStep` degrees.
float witherRotlerp(float from, float to, float maxStep);

// --- Chicken jockeys ---
// A baby zombie (ZombieEntity.setBaby) riding a chicken. The zombie egg makes one 5% of the time.
// The baby is the zombie at half size: EntityType scales its box by 0.5, and its eyes are at 0.93.
constexpr float kBabyScale = 0.5f;
constexpr float kBabyEyeHeight = 0.93f;
// ChickenEntity.positionRider: the rider sits half the chicken's height up its back, 0.1 blocks behind its middle.
constexpr float kChickenRiderBehind = 0.1f;

// LivingEntity.tickDeath: the body is removed 20 ticks after dying.
constexpr int kMobDeathTicks = 20;
// LivingEntity.hurtDuration: the red flash lasts 10 ticks.
constexpr int kMobHurtTicks = 10;

// --- Models (LivingRenderer + each mob's model) ---
struct MobPose {
    Vec3d position;            // feet, grid space
    float bodyYaw = 0;         // degrees, Minecraft yaw (0 = south, +Z)
    float headYaw = 0;         // relative to the body, degrees (netHeadYaw)
    float headPitch = 0;       // degrees, positive looks down
    float limbSwing = 0;       // walk cycle position
    float limbSwingAmount = 0; // 0 standing .. 1 full walk
    float ageInTicks = 0;      // idle sway
    float attackAnim = 0;      // 0..1 through an arm swing (SwingState::attackAnimAt)
    bool aggressive = false;   // zombie arms raised
    bool baby = false;         // zombie: BipedModel.young (a 0.75-scale head over a half-size body)
    bool riding = false;       // zombie: BipedModel.riding, seated astride its mount
    // Ravager: ticks left of its bite, stun and roar (RavagerBrain's counters, less the partial tick),
    // or 0 when not doing it.
    float attackTicks = 0;
    float stunnedTicks = 0;
    float roarTicks = 0;
    // Skeleton: ticks the bow has been drawn (the pulling sprites and nothing else), or < 0.
    float drawTicks = -1.0f;
    // Creeper: getSwelling (0 until the fuse is lit).
    float swelling = 0.0f;
    // Ghast: charging a fireball (the open-mouthed texture).
    bool charging = false;
    // Wither: spawning ticks left (it grows, flashing), whether its shield is up, and its side heads' aim
    // relative to the body (degrees; yaw like headYaw, pitch positive down).
    float invulnerableTicks = 0.0f;
    bool powered = false;
    float sideHeadYaw[2] = {0.0f, 0.0f};
    float sideHeadPitch[2] = {0.0f, 0.0f};
    // Ticks since death plus the partial tick, or < 0 while alive (LivingRenderer's topple).
    float deathTicks = -1.0f;
    DyeColor team = DyeColor::Red;  // picks the red or blue texture
};
// Quads for a mob, in grid space. The game tints them red while the mob is hurt or dying
// (LivingRenderer's overlay), from hurt time and deathTicks.
void appendMobQuads(MobType type, const MobPose& pose, std::vector<Quad>& out);
// The white overlay drawn over the mob (the creeper's flash), 0..1; the game draws it as a second pass.
float mobWhiteOverlay(MobType type, const MobPose& pose);
// WitherSkullRenderer: the wither skull projectile, GenericHeadModel's 8-pixel head (the wither texture at
// 0,35; the flashing blue one when "dangerous"), centred on `pos`, turned to its flight (Minecraft degrees).
void appendWitherSkullQuads(const Vec3d& pos, float yawDeg, float pitchDeg, bool dangerous, DyeColor team,
                            std::vector<Quad>& out);
// WindChargeRenderer / WindChargeModel: the wind charge projectile, centred on `pos`. Its swirl and its core spin
// 16 degrees a tick in opposite directions (`ageTicks`, fractional), and the texture scrolls (breezeWind).
void appendWindChargeQuads(const Vec3d& pos, float ageTicks, std::vector<Quad>& out);
// Quads drawn additively over the mob, in the same space (the wither's shield, WitherAuraLayer: its model
// inflated 0.5, Texture::WitherArmor scrolling). Empty when there's none.
void appendMobOverlayQuads(MobType type, const MobPose& pose, std::vector<Quad>& out);

// --- Lead (CreatureEntity.tickLeash) ---
// A leashed mob always walks to the point 2 blocks short of its holder (Minecraft only does within 6 blocks, but a
// walker given no goal there is stopped dead by the NextBot, so it could never follow a minecart), and beyond 6
// blocks is also pulled by 0.4 * d^2 per axis (d = the unit vector to the holder, sign kept). It never lets go.
constexpr double kLeashPullDistance = 6.0;
constexpr double kLeashSlack = 2.0;
struct LeashTick {
    Vec3d pull{0, 0, 0};      // blocks/tick added to the mob's velocity
    bool walk = false;
    Vec3d walkTo{0, 0, 0};
};
inline LeashTick leashTick(const Vec3d& mobPos, const Vec3d& holderPos) {
    LeashTick t;
    const Vec3d d = holderPos - mobPos;
    const double dist = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (dist > kLeashPullDistance) {
        const double ux = d.x / dist, uy = d.y / dist, uz = d.z / dist;
        t.pull = {std::copysign(ux * ux * 0.4, ux), std::copysign(uy * uy * 0.4, uy), std::copysign(uz * uz * 0.4, uz)};
    }
    t.walk = true;
    t.walkTo = dist > 1.0e-9 ? mobPos + d * (std::max(dist - kLeashSlack, 0.0) / dist) : mobPos;
    return t;
}

}  // namespace steve
