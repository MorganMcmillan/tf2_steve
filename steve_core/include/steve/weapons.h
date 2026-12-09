// Weapon maths from BowItem, CrossbowItem, AbstractArrowEntity, PlayerEntity
// (1.14.4). Units are Minecraft's: blocks, ticks
// (1/20 s), half-hearts. The engine scales damage to TF2 numbers.
#pragma once

#include <array>

#include "steve/direction.h"
#include "steve/block_state.h"
#include "steve/java_random.h"
#include "steve/optional.h"
#include "steve/world.h"

namespace steve {

// --- Bow ---
// Steve balance: the bow draws this many times faster than vanilla (full draw in ~14 ticks, not 20).
constexpr float kBowDrawSpeedMultiplier = 1.5f;
// Skeletons keep the old 3x draw (full draw in 7 ticks).
constexpr float kMobBowDrawSpeedMultiplier = 3.0f;
// BowItem.getPowerForTime: 0..1 from ticks the bow was drawn.
float bowPowerForTime(int ticksDrawn, float speed = kBowDrawSpeedMultiplier);
// BowItem.releaseUsing: shots below 0.1 power are not fired.
inline bool bowCanFire(float power) { return power >= 0.1f; }
// Velocity is power * 3 blocks/tick; a full draw (power == 1) is a crit arrow.
inline float bowVelocity(float power) { return power * 3.0f; }
// Bow arrows use vanilla damage (baseDamage 2.0). Set this as ArrowState::baseDamage when the bow fires.
constexpr double kBowArrowBaseDamage = 2.0;
inline bool bowIsCrit(float power) { return power == 1.0f; }

// --- Crossbow (multishot) ---
constexpr int kCrossbowChargeTicks = 25;      // CrossbowItem.getChargeDuration (no Quick Charge)
constexpr float kCrossbowVelocity = 3.15f;    // CrossbowItem.getShootingPower (arrows)
constexpr float kCrossbowInaccuracy = 1.0f;
// CrossbowItem.getPowerForTime: charge fraction, 1 when loaded.
float crossbowChargeForTime(int ticksCharged);
// CrossbowItem.performShooting with Multishot: three arrows, rotated 0, -10
// and +10 degrees about the shooter's up vector. Crossbow arrows are always crits.
constexpr std::array<float, 3> kMultishotAngles = {0.0f, -10.0f, 10.0f};

// AbstractArrowEntity.shootFromRotation + shoot: launch velocity for a shot
// fired at (pitch, yaw) in Minecraft degrees (yaw 0 = south, pitch + = down),
// rotated by `spreadDeg` about the shooter's up vector, with Minecraft's
// gaussian inaccuracy, plus the shooter's own velocity.
Vec3d arrowLaunchVelocity(float pitchDeg, float yawDeg, float velocity, float inaccuracy, float spreadDeg,
                          const Vec3d& shooterVelocity, bool shooterOnGround, JavaRandom& random);

// AbstractArrowEntity.onHitEntity: ceil(speed * baseDamage), crits add
// random(0 .. dmg/2 + 1).
int arrowDamage(double speed, double baseDamage, bool crit, JavaRandom& random);

// BowItem.releaseUsing: the arrow a bow releases after `ticksDrawn` ticks of drawing, or none if
// the draw was too short to fire. Uses the bow's power, velocity, crit and Steve's damage buff;
// the engine spawns the entity and calls SteveWorld::tickArrow on it each tick.
Optional<ArrowState> bowShoot(int ticksDrawn, float pitchDeg, float yawDeg, const Vec3d& eyePos,
                              const Vec3d& shooterVelocity, bool shooterOnGround, int ownerId, JavaRandom& random);

// Minecraft's view vector (Entity.getVectorForRotation) for (pitch, yaw) in Minecraft degrees.
Vec3d lookVector(float pitchDeg, float yawDeg);

// --- Ender pearl (EnderPearlItem, ThrowableEntity, EnderPearlEntity) ---
constexpr float kPearlVelocity = 1.5f;     // EnderPearlItem: shootFromRotation(..., 0, 1.5F, 1.0F)
constexpr float kPearlInaccuracy = 1.0f;
constexpr float kPearlGravity = 0.03f;     // ThrowableEntity.getGravity
constexpr int kPearlCooldownTicks = 20;    // EnderPearlItem: getCooldowns().addCooldown(this, 20)
constexpr float kPearlFallDamage = 5.0f;   // EnderPearlEntity.onHit: hurt(DamageSource.FALL, 5.0F)
// ThrowableEntity.shoot: launch velocity, with the thrower's own velocity added.
Vec3d pearlLaunchVelocity(float pitchDeg, float yawDeg, const Vec3d& shooterVelocity, bool shooterOnGround,
                          JavaRandom& random);

// --- Ghast fireball (DamagingProjectileEntity, FireballEntity) ---
constexpr double kFireballAcceleration = 0.1;  // DamagingProjectileEntity: power = dir / |dir| * 0.1
constexpr float kFireballInertia = 0.95f;      // DamagingProjectileEntity.getInertia
constexpr double kFireballSpawnDistance = 1.0; // ahead of the shooter's eye, clear of its own hull
// A fireball leaving the shooter's eye along its view: it starts at rest and accelerates
// (top speed 0.1 * 0.95 / 0.05 = 1.9 blocks/tick).
FireballState fireballLaunch(float pitchDeg, float yawDeg, const Vec3d& eyePos, int ownerId, const BlockOwner& owner);
// A mob's fireball or wither skull (GhastEntity's FireballAttackGoal, WitherEntity.performRangedAttack): from
// `from` toward `toward` (a direction, any length), scattered and accelerating like the constructor does.
FireballState mobFireballLaunch(const Vec3d& from, const Vec3d& toward, int ownerId, const BlockOwner& owner,
                                JavaRandom& random);
// Reflection (TF2 airblast, like DamagingProjectileEntity.hurt): send it along `dir` at its current
// speed, accelerating that way, now owned and credited to the reflector.
void fireballRedirect(FireballState& fireball, const Vec3d& dir, int newOwnerId, const BlockOwner& newOwner);

// --- Melee (PlayerEntity.attack) ---
// PlayerEntity.getAttackStrengthScale: recharge 0..1. Swords have attack
// speed 1.6, so a full swing takes 12.5 ticks.
constexpr float kSwordAttackSpeed = 1.6f;
constexpr float kSwordDamage = 6.0f;  // iron sword, half-hearts: 1 + (3 + IRON's 2); at full attack strength
// The alternate melee tools, swung like the sword. Damage is half-hearts at full strength (1 + the item's
// attack damage + the tier's), speed is attacks per second.
struct MeleeTool { float damage; float attackSpeed; };
constexpr MeleeTool kSword = {kSwordDamage, kSwordAttackSpeed};
constexpr MeleeTool kDiamondAxe = {9.0f, 1.0f};      // AxeItem: 5 + diamond's 3 + 1; speed -3.0
constexpr MeleeTool kDiamondPickaxe = {5.0f, 1.2f};  // PickaxeItem: 1 + diamond's 3 + 1; speed -2.8
constexpr MeleeTool kNetheriteHoe = {1.0f, 4.0f};    // HoeItem: 1 (hoes ignore the tier bonus); speed 0
constexpr MeleeTool kMace = {6.0f, 0.6f};            // MaceItem: 1 + 5; speed -3.4 (a swing takes 33 ticks)
// Steve balance: a diamond pickaxe kill grants TF2's speed boost for this long, and a charged netherite hoe hit
// heals this fraction of his maximum health.
constexpr float kPickaxeKillBoostSeconds = 3.0f;
constexpr float kHoeHealFraction = 0.10f;
float attackStrengthScale(int ticksSinceLastSwing, float attackSpeed = kSwordAttackSpeed, float adjustTicks = 0.5f);

// --- Mace (MaceItem) ---
constexpr float kMaceSmashFallThreshold = 1.5f;   // SMASH_ATTACK_FALL_THRESHOLD: a smash needs more than this many blocks of fall
constexpr float kMaceHeavyFallThreshold = 5.0f;   // SMASH_ATTACK_HEAVY_THRESHOLD: heavier sound, double knockback
constexpr float kMaceKnockbackRadius = 3.5f;      // SMASH_ATTACK_KNOCKBACK_RADIUS
constexpr float kMaceKnockbackPower = 0.7f;       // SMASH_ATTACK_KNOCKBACK_POWER (also the upward push)
// MaceItem.canSmashAttack (without elytra): he fell far enough.
inline bool maceCanSmash(float fallDistance) { return fallDistance > kMaceSmashFallThreshold; }
// MaceItem.getAttackDamageBonus: half-hearts added after the attack-strength scaling (4 a block for the first 3,
// 2 a block up to 8, 1 a block after that); 0 unless maceCanSmash.
float maceSmashBonus(float fallDistance);
// MaceItem.getKnockbackPower: horizontal push on a mob `distance` blocks from the victim (before its resistance).
float maceKnockback(float distance, float fallDistance);

// --- Wind charge (WindChargeItem, WindCharge, AbstractWindCharge) and the Wind Burst enchantment ---
constexpr float kWindChargeVelocity = 1.5f;       // WindChargeItem.PROJECTILE_SHOOT_POWER
constexpr float kWindChargeInaccuracy = 1.0f;
constexpr float kWindChargeRadius = 1.2f;         // WindCharge.RADIUS
constexpr float kWindChargeKnockback = 1.22f;     // its SimpleExplosionDamageCalculator's knockback multiplier
constexpr float kWindChargeDirectDamage = 1.0f;   // AbstractWindCharge.onHitEntity: hurt(windCharge, 1.0F) half-hearts
constexpr float kWindChargeBurstOffset = 0.25f;   // AbstractWindCharge.onHitBlock: the burst sits this far out along the face normal
constexpr int kWindChargeCooldownTicks = 10;      // WindChargeItem: the 0.5 s throw delay
constexpr float kWindBurstRadius = 3.5f;          // wind_burst.json: explode radius
constexpr float kWindBurstKnockback[3] = {1.2f, 1.75f, 2.2f};  // levels I-III
// ServerExplosion.hurtEntities: (1 - distance / (2 * radius)) * multiplier, 0 past the doubled radius. Blocks per
// tick of velocity before exposure (the engine multiplies by how much of the target the centre can see).
float windKnockback(float distance, float radius, float multiplier);
// WindChargeItem.use: it flies straight from the shooter's eye (Projectile.spawnProjectileFromRotation with
// velocity 1.5, inaccuracy 1) with no gravity and no drag, plus the shooter's own velocity. Flight reuses
// SteveWorld::tickFireball (zero power, inertia 1).
FireballState windChargeLaunch(float pitchDeg, float yawDeg, const Vec3d& eyePos, const Vec3d& shooterVelocity,
                               bool shooterOnGround, int ownerId, const BlockOwner& owner, JavaRandom& random);

struct MeleeState {
    float attackStrength = 1.0f;  // attackStrengthScale(...)
    float fallDistance = 0.0f;
    bool onGround = true;
    bool onLadder = false;
    bool inWater = false;
    bool isPassenger = false;     // riding a minecart
    bool sprinting = false;
    float airSeconds = 0.0f;      // how long he has been off the ground
};
// The sword crit condition: Steve has been in the air (not on ground, ladder, in water or riding) for at
// least minAirSeconds (negative: no air needed, crits on the ground too), regardless of whether he is rising or falling. Steve turns it into a full TF2 crit.
bool isMeleeJumpCrit(const MeleeState& s, float minAirSeconds = 0.0f);
// Damage multiplier from attack strength: 0.2 + s^2 * 0.8.
inline float meleeStrengthMultiplier(float s) { return 0.2f + s * s * 0.8f; }

// --- Mining (Block.getDestroyProgress, PlayerEntity.getDigSpeed) ---
// Steve breaks blocks as if holding shears or an iron pickaxe, whichever the block wants:
// wool with shears (speed 5), rails with an iron pickaxe (speed 6).
// TNT is an instabreak.
// Returns the fraction of the block broken per game tick; 1 or more means instantly.
float miningProgressPerTick(BlockState state);
// Ticks of continuous mining to break the block (ceil(1 / progress)).
int miningTicks(BlockState state);

}  // namespace steve
