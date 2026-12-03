#include "steve/mobs.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace steve {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// Attributes (each entity's registerAttributes over SharedMonsterAttributes' and MobEntity's
// defaults: 20 health, 2 damage, 16 follow range) and EntityType sizes. Eye heights are the
// entity's getStandingEyeHeight, or 0.85 of the height. Egg colours are SpawnEggItem's.
const MobStats kMobStats[static_cast<int>(MobType::Count)] = {
    // name               hp   dmg  speed  range armor  w     h     eye    scale   egg 1     egg 2
    {"zombie",          20,  3,   0.23f, 35,   2,   0.6f, 1.95f, 1.74f,  1.0f,   44975,    7969893},
    {"skeleton",        20,  2,   0.25f, 16,   0,   0.6f, 1.99f, 1.74f,  1.0f,   12698049, 4802889},
    {"wither_skeleton", 20,  4,   0.25f, 16,   0,   0.7f, 2.4f,  2.1f,   1.2f,   1315860,  4672845},
    {"creeper",         20,  2,   0.25f, 16,   0,   0.6f, 1.7f,  1.445f, 1.0f,   894731,   0},
    {"vindicator",      24,  5,   0.35f, 12,   0,   0.6f, 1.95f, 1.6575f, 0.9375f, 9804699, 2580065},
    {"ravager",         100, 12,  0.3f,  32,   0,   1.95f, 2.2f, 1.87f,  1.0f,   7697520,  5984329},
    {"ghast",           10,  6,   0.7f,  100,  0,   4.0f, 4.0f,  2.6f,   4.5f,   16382457, 12369084},
};

struct V3 {
    float x, y, z;
};

V3 rotateRad(V3 v, Axis axis, float a) {
    const float c = std::cos(a), s = std::sin(a);
    switch (axis) {
        case Axis::X: return {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
        case Axis::Y: return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
        case Axis::Z: return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
    }
    return v;
}

Direction nearestFace(const V3 corners[4]) {
    const V3 e1{corners[1].x - corners[0].x, corners[1].y - corners[0].y, corners[1].z - corners[0].z};
    const V3 e2{corners[2].x - corners[0].x, corners[2].y - corners[0].y, corners[2].z - corners[0].z};
    return getNearest(e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x);
}

// RendererModel.addBox: a textured box in model pixels. `inflate` grows it on every side
// (the hat layer); `mirror` swaps its x extents (ModelBox with RendererModel.mirror).
struct Cuboid {
    int u, v;
    float x0, y0, z0;
    int w, h, d;
    float inflate;
    bool mirror;
};

// A RendererModel's rotation point (pixels) and angles (radians).
struct Part {
    float x = 0, y = 0, z = 0;
    float xRot = 0, yRot = 0, zRot = 0;
};

// LivingRenderer's placement of the model: rotate Y(180 - yaw), the death topple about Z,
// scale(-1, -1, 1), the renderer's own scale, translate(0, -1.501, 0).
struct Placement {
    Vec3d position;
    float bodyYaw;
    float scale;
    float deathAngle;  // degrees
    float yOffset;     // blocks, after the rotations
    float texW, texH;
    Texture texture;
    DyeColor color;
};

void appendCuboid(const Cuboid& c, const Part& part, const Placement& pl, std::vector<Quad>& out) {
    constexpr float kPx = 0.0625f;
    float x0 = c.x0 - c.inflate, y0 = c.y0 - c.inflate, z0 = c.z0 - c.inflate;
    float x1 = c.x0 + c.w + c.inflate, y1 = c.y0 + c.h + c.inflate, z1 = c.z0 + c.d + c.inflate;
    if (c.mirror) std::swap(x0, x1);
    const V3 p[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                     {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    const int u = c.u, v = c.v, w = c.w, h = c.h, d = c.d;
    // ModelBox's six TexturedQuads: east, west, down, up, north, south.
    struct Poly { int idx[4]; int u0, v0, u1, v1; };
    const Poly polys[6] = {
        {{5, 1, 2, 6}, u + d + w, v + d, u + d + w + d, v + d + h},
        {{0, 4, 7, 3}, u, v + d, u + d, v + d + h},
        {{5, 4, 0, 1}, u + d, v, u + d + w, v + d},
        {{2, 3, 7, 6}, u + d + w, v + d, u + d + w + w, v},
        {{1, 0, 3, 2}, u + d, v + d, u + d + w, v + d + h},
        {{4, 5, 6, 7}, u + d + w + d, v + d, u + d + w + d + w, v + d + h},
    };
    const BlockPos block = BlockPos::containing(pl.position);
    for (const Poly& poly : polys) {
        // TexturedQuad: vertex 0 takes (u1, v0), 1 (u0, v0), 2 (u0, v1), 3 (u1, v1).
        const float us[4] = {poly.u1 / pl.texW, poly.u0 / pl.texW, poly.u0 / pl.texW, poly.u1 / pl.texW};
        const float vs[4] = {poly.v0 / pl.texH, poly.v0 / pl.texH, poly.v1 / pl.texH, poly.v1 / pl.texH};
        Quad q;
        V3 world[4];
        for (int i = 0; i < 4; ++i) {
            // RendererModel.render: translate(point), rotate Z, Y, X, then the box, all in pixels * 1/16.
            V3 m{p[poly.idx[i]].x * kPx, p[poly.idx[i]].y * kPx, p[poly.idx[i]].z * kPx};
            m = rotateRad(m, Axis::X, part.xRot);
            m = rotateRad(m, Axis::Y, part.yRot);
            m = rotateRad(m, Axis::Z, part.zRot);
            m = {m.x + part.x * kPx, m.y + part.y * kPx, m.z + part.z * kPx};
            m = {-m.x * pl.scale, (1.501f - m.y) * pl.scale, m.z * pl.scale};
            if (pl.deathAngle != 0.0f) m = rotateRad(m, Axis::Z, pl.deathAngle * kDegToRad);
            m = rotateRad(m, Axis::Y, (180.0f - pl.bodyYaw) * kDegToRad);
            m.y += pl.yOffset;
            world[i] = {static_cast<float>(pl.position.x) + m.x, static_cast<float>(pl.position.y) + m.y,
                        static_cast<float>(pl.position.z) + m.z};
            q.v[i] = MeshVertex{world[i].x, world[i].y, world[i].z, us[i], vs[i]};
        }
        q.texture = pl.texture;
        q.color = pl.color;
        q.face = nearestFace(world);
        q.shade = faceShade(q.face);
        q.cutout = true;
        q.doubleSided = true;  // scale(-1, -1, 1) flips the winding; draw both sides
        q.block = block;
        out.push_back(q);
    }
}

// LivingRenderer.setupRotations: the death topple, 90 degrees over sqrt((t - 1) / 20 * 1.6).
// The model pivots about its feet, so it's lifted by half its width to keep the fallen side
// out of the floor.
void applyDeath(float deathTicks, float halfWidth, Placement& pl) {
    if (deathTicks < 0.0f) return;
    float f = (deathTicks - 1.0f) / 20.0f * 1.6f;
    f = f < 0.0f ? 0.0f : std::sqrt(f);
    if (f > 1.0f) f = 1.0f;
    pl.deathAngle = f * 90.0f;
    pl.yOffset += halfWidth * pl.scale * std::sin(pl.deathAngle * kDegToRad);
}

// --- BipedModel ---
struct Biped {
    Part head, hat, body, rightArm, leftArm, rightLeg, leftLeg;
};

// BipedModel.setupAnim for a mob on foot with empty hands (no riding, swimming, sneaking or items).
// attackTime is the model's attackTime (LivingEntity.getAttackAnim); the main arm is the right.
Biped bipedSetupAnim(const MobPose& pose) {
    Biped b;
    b.rightArm.x = -5; b.rightArm.y = 2;
    b.leftArm.x = 5; b.leftArm.y = 2;
    b.rightLeg.x = -1.9f; b.rightLeg.y = 12; b.rightLeg.z = 0.1f;
    b.leftLeg.x = 1.9f; b.leftLeg.y = 12; b.leftLeg.z = 0.1f;
    b.head.yRot = pose.headYaw * kDegToRad;
    b.head.xRot = pose.headPitch * kDegToRad;
    const float ls = pose.limbSwing * 0.6662f, la = pose.limbSwingAmount;
    b.rightArm.xRot = std::cos(ls + kPi) * 2.0f * la * 0.5f;
    b.leftArm.xRot = std::cos(ls) * 2.0f * la * 0.5f;
    b.rightLeg.xRot = std::cos(ls) * 1.4f * la;
    b.leftLeg.xRot = std::cos(ls + kPi) * 1.4f * la;

    const float attackTime = pose.attackAnim;
    if (attackTime > 0.0f) {
        b.body.yRot = std::sin(std::sqrt(attackTime) * kPi * 2.0f) * 0.2f;
        b.rightArm.z = std::sin(b.body.yRot) * 5.0f;
        b.rightArm.x = -std::cos(b.body.yRot) * 5.0f;
        b.leftArm.z = -std::sin(b.body.yRot) * 5.0f;
        b.leftArm.x = std::cos(b.body.yRot) * 5.0f;
        b.rightArm.yRot += b.body.yRot;
        b.leftArm.yRot += b.body.yRot;
        b.leftArm.xRot += b.body.yRot;
        float f = 1.0f - attackTime;
        f *= f;
        f *= f;
        f = 1.0f - f;
        const float f1 = std::sin(f * kPi);
        const float f2 = std::sin(attackTime * kPi) * -(b.head.xRot - 0.7f) * 0.75f;
        b.rightArm.xRot -= f1 * 1.2f + f2;
        b.rightArm.yRot += b.body.yRot * 2.0f;
        b.rightArm.zRot += std::sin(attackTime * kPi) * -0.4f;
    }

    // Idle sway.
    b.rightArm.zRot += std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
    b.leftArm.zRot -= std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
    b.rightArm.xRot += std::sin(pose.ageInTicks * 0.067f) * 0.05f;
    b.leftArm.xRot -= std::sin(pose.ageInTicks * 0.067f) * 0.05f;
    b.hat = b.head;
    return b;
}

// AbstractZombieModel.setupAnim: arms held out in front, raised further when aggressive,
// and its own swing.
void zombieArms(const MobPose& pose, Biped& b) {
    const float attackTime = pose.attackAnim;
    const float f = std::sin(attackTime * kPi);
    const float f1 = std::sin((1.0f - (1.0f - attackTime) * (1.0f - attackTime)) * kPi);
    b.rightArm.zRot = 0.0f;
    b.leftArm.zRot = 0.0f;
    b.rightArm.yRot = -(0.1f - f * 0.6f);
    b.leftArm.yRot = 0.1f - f * 0.6f;
    const float raised = -kPi / (pose.aggressive ? 1.5f : 2.25f);
    b.rightArm.xRot = raised + f * 1.2f - f1 * 0.4f;
    b.leftArm.xRot = raised + f * 1.2f - f1 * 0.4f;
    b.rightArm.zRot += std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
    b.leftArm.zRot -= std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
    b.rightArm.xRot += std::sin(pose.ageInTicks * 0.067f) * 0.05f;
    b.leftArm.xRot -= std::sin(pose.ageInTicks * 0.067f) * 0.05f;
}

// BipedModel's boxes (old-style 64x32 layout: the left limbs mirror the right ones' texture).
void appendBiped(const Biped& b, const Placement& pl, std::vector<Quad>& out) {
    appendCuboid({0, 0, -4, -8, -4, 8, 8, 8, 0.0f, false}, b.head, pl, out);
    appendCuboid({32, 0, -4, -8, -4, 8, 8, 8, 0.5f, false}, b.hat, pl, out);
    appendCuboid({16, 16, -4, 0, -2, 8, 12, 4, 0.0f, false}, b.body, pl, out);
    appendCuboid({40, 16, -3, -2, -2, 4, 12, 4, 0.0f, false}, b.rightArm, pl, out);
    appendCuboid({40, 16, -1, -2, -2, 4, 12, 4, 0.0f, true}, b.leftArm, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 12, 4, 0.0f, false}, b.rightLeg, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 12, 4, 0.0f, true}, b.leftLeg, pl, out);
}

}  // namespace

const MobStats& mobStats(MobType type) {
    const int i = static_cast<int>(type);
    return kMobStats[i >= 0 && i < static_cast<int>(MobType::Count) ? i : 0];
}

float mobGroundSpeed(float movementSpeedAttribute, float speedModifier) {
    constexpr float kSlipperiness = 0.6f;
    const float speed = movementSpeedAttribute * speedModifier;  // MoveControl: setSpeed and zza
    const float accel = speed * speed * (0.21600002f / (kSlipperiness * kSlipperiness * kSlipperiness));
    return accel / (1.0f - kSlipperiness * 0.91f);
}

float mobTf2Scale(int steveMaxHealth) {
    return steveMaxHealth > 0 ? static_cast<float>(steveMaxHealth) / 20.0f : 1.0f;
}

double meleeReachSqr(float mobWidth, float targetWidth) {
    return static_cast<double>(mobWidth * 2.0f * mobWidth * 2.0f + targetWidth);
}

float damageAfterArmor(float damage, float armor) {
    const float toughness = 0.0f;
    const float f = 2.0f + toughness / 4.0f;
    const float absorbed = std::min(std::max(armor - damage / f, armor * 0.2f), 20.0f);
    return damage * (1.0f - absorbed / 25.0f);
}

void SwingState::swing() {
    // LivingEntity.swing: restart unless already past the first half of a swing.
    if (!swinging || swingTime >= 3 || swingTime < 0) {
        swingTime = -1;
        swinging = true;
    }
}

void SwingState::tick() {
    // LivingEntity.updateSwingTime with the default 6-tick swing.
    constexpr int kDuration = 6;
    oAttackAnim = attackAnim;
    if (swinging) {
        ++swingTime;
        if (swingTime >= kDuration) {
            swingTime = 0;
            swinging = false;
        }
    } else {
        swingTime = 0;
    }
    attackAnim = static_cast<float>(swingTime) / kDuration;
}

float SwingState::attackAnimAt(float partialTick) const {
    float f = attackAnim - oAttackAnim;
    if (f < 0.0f) f += 1.0f;
    return oAttackAnim + f * partialTick;
}

void MeleeBrain::start() {
    active = true;
    aggressive = true;
    raiseArmTicks = 0;
}

void MeleeBrain::stop() {
    active = false;
    aggressive = false;
}

bool MeleeBrain::tick(double distSqr, double reachSqr, bool zombieArms) {
    if (!active) start();
    // MeleeAttackGoal.tick / checkAndPerformAttack.
    attackTime = std::max(attackTime - 1, 0);
    bool hit = false;
    if (distSqr <= reachSqr && attackTime <= 0) {
        attackTime = 20;
        hit = true;
    }
    if (zombieArms) {
        // ZombieAttackGoal.tick: arms up from the fifth tick, lowered for the first half of each cooldown.
        ++raiseArmTicks;
        aggressive = raiseArmTicks >= 5 && attackTime < 10;
    }
    return hit;
}

void appendMobQuads(MobType type, const MobPose& pose, std::vector<Quad>& out) {
    const MobStats& stats = mobStats(type);
    Placement pl;
    pl.position = pose.position;
    pl.bodyYaw = pose.bodyYaw;
    pl.scale = stats.renderScale;
    pl.deathAngle = 0.0f;
    pl.yOffset = 0.0f;
    pl.color = pose.team;
    switch (type) {
        case MobType::Zombie: {
            pl.texture = Texture::Zombie;
            pl.texW = 64;
            pl.texH = 64;
            applyDeath(pose.deathTicks, 0.5f, pl);
            Biped b = bipedSetupAnim(pose);
            zombieArms(pose, b);
            appendBiped(b, pl, out);
            break;
        }
        default:
            break;  // added with each mob
    }
}

}  // namespace steve
