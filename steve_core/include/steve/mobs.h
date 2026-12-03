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
    // Ticks since death plus the partial tick, or < 0 while alive (LivingRenderer's topple).
    float deathTicks = -1.0f;
    DyeColor team = DyeColor::Red;  // picks the red or blue texture
};
// Quads for a mob, in grid space. The game tints them red while the mob is hurt or dying
// (LivingRenderer's overlay), from hurt time and deathTicks.
void appendMobQuads(MobType type, const MobPose& pose, std::vector<Quad>& out);

}  // namespace steve
