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

#include <cstdint>
#include <vector>

#include "steve/block_state.h"
#include "steve/meshing.h"
#include "steve/direction.h"
#include "steve/java_random.h"

namespace steve {

enum class MobType : uint8_t { Zombie, Skeleton, WitherSkeleton, Creeper, Vindicator, Ravager, Ghast, Count };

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
// balance: like Steve's own bow (weapons.h kBowDrawSpeedMultiplier) it all runs 3 times as fast, a full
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
    Result tick(double distSqr, bool canSee, float rollA, float rollB);
    // The goal stops (no target): put the bow down.
    void stop();
};
// BowItem.getPowerForTime at Steve's bow's draw speed (weapons.h bowPowerForTime).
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
    Result tick(bool hasTarget, double distSqr, bool canSee);
    // getSwelling: 0..1 (and a little over) through the fuse, between ticks.
    float swellingAt(float partialTick) const;
};
// CreeperRenderer.scale: the swelling creeper's horizontal and vertical stretch.
void creeperSwellScale(float swelling, float& horizontal, float& vertical);
// CreeperRenderer.getOverlayColor: the white flash's strength (0..1), blinking as the fuse runs.
float creeperFlashAlpha(float swelling);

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
    // Ravager: ticks left of its bite, stun and roar (RavagerBrain's counters, less the partial tick),
    // or 0 when not doing it.
    float attackTicks = 0;
    float stunnedTicks = 0;
    float roarTicks = 0;
    // Skeleton: ticks the bow has been drawn (the pulling sprites and nothing else), or < 0.
    float drawTicks = -1.0f;
    // Creeper: getSwelling (0 until the fuse is lit).
    float swelling = 0.0f;
    // Ticks since death plus the partial tick, or < 0 while alive (LivingRenderer's topple).
    float deathTicks = -1.0f;
    DyeColor team = DyeColor::Red;  // picks the red or blue texture
};
// Quads for a mob, in grid space. The game tints them red while the mob is hurt or dying
// (LivingRenderer's overlay), from hurt time and deathTicks.
void appendMobQuads(MobType type, const MobPose& pose, std::vector<Quad>& out);
// The white overlay drawn over the mob (the creeper's flash), 0..1; the game draws it as a second pass.
float mobWhiteOverlay(MobType type, const MobPose& pose);

}  // namespace steve
