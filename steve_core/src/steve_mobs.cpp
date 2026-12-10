#include "steve/mobs.h"

#include "steve/entity_models.h"
#include "steve/weapons.h"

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
const MobStats kMobStats[static_cast<int>(MobType::Total)] = {
// The last six columns: speed with a target (RavagerEntity.aiStep lerps to 0.35), maxUpStep,
// getMaxHeadYRot, ATTACK_KNOCKBACK, the width in the melee reach (RavagerEntity.AttackGoal: 0.1 less) and
// the attack goal's speed modifier (AbstractSkeletonEntity's melee goal: 1.2).
// Damage includes the held weapon's modifier: the wither skeleton's stone sword (+4) and the vindicator's
// iron axe (+8).
    // name               hp   dmg  speed  range armor  w     h     eye    scale   egg 1     egg 2     tspeed step head kb    reach  chase
    {"zombie",          20,  3,   0.23f, 35,   2,   0.6f, 1.95f, 1.74f,  1.0f,   44975,    7969893,  0.23f, 0.6f, 75, 0.0f, 0.6f,  1.0f},
    {"skeleton",        20,  2,   0.25f, 16,   0,   0.6f, 1.99f, 1.74f,  1.0f,   12698049, 4802889,  0.25f, 0.6f, 75, 0.0f, 0.6f,  1.0f},
    {"wither_skeleton", 20,  8,   0.25f, 16,   0,   0.7f, 2.4f,  2.1f,   1.2f,   1315860,  4672845,  0.25f, 0.6f, 75, 0.0f, 0.7f,  1.2f},
    {"creeper",         20,  2,   0.25f, 16,   0,   0.6f, 1.7f,  1.445f, 1.0f,   894731,   0,        0.25f, 0.6f, 75, 0.0f, 0.6f,  1.0f},
    {"vindicator",      24,  13,  0.35f, 12,   0,   0.6f, 1.95f, 1.6575f, 0.9375f, 9804699, 2580065, 0.35f, 0.6f, 75, 0.0f, 0.6f, 1.0f},
    {"ravager",         100, 12,  0.3f,  32,   0,   1.95f, 2.2f, 1.87f,  1.0f,   7697520,  5984329,  0.35f, 1.0f, 45, 1.5f, 1.85f, 1.0f},
    // Intentional buff: Ghasts are so big they die almost instantly.
    {"ghast",           40,  6,   0.7f,  100,  0,   4.0f, 4.0f,  2.6f,   4.5f,   16382457, 12369084, 0.7f,  0.6f, 75, 0.0f, 4.0f,  1.0f},
    // The wither's damage is its skull's (WitherSkullEntity.onHit: 8); no spawn egg (it's summoned).
    {"wither",          300, 8,   0.6f,  40,   4,   0.9f, 3.5f,  2.975f, 2.0f,   0,        0,        0.6f,  0.6f, 75, 0.0f, 0.9f,  1.0f},
    // EndermanEntity attributes (40 health, 7 damage, 64 follow range, 1.0 step height); its eggs are 1447446 and 0.
    // With a target, Enderman.setTarget adds SPEED_MODIFIER_ATTACKING (+0.15).
    {"enderman",        40,  7,   0.3f,  64,   0,   0.6f, 2.9f,  2.55f,  1.0f,   1447446,  0,        0.45f, 1.0f, 75, 0.0f, 0.6f,  1.0f},
    // The large magma cube (size 4, mobs.h's magmaCube* give the rest): 16 health, speed 0.6, armor 12, damage 4 + 2,
    // 0.52 blocks wide per size and an eye height of 0.325 per size. The model is drawn at the size.
    {"magma_cube",      16,  6,   0.6f,  16,   12,  2.08f, 2.08f, 1.3f,   4.0f,   3407872,  16579584, 0.6f,  0.6f, 75, 0.0f, 2.08f, 1.0f},
    // PiglinBrute: 50 health, 7 damage plus the golden axe's 6, speed 0.35, follow range 12.
    {"piglin_brute",    50,  13,  0.35f, 12,   0,   0.6f, 1.95f, 1.79f,  1.0f,   5843472,  16380836, 0.35f, 0.6f, 75, 0.0f, 0.6f,  1.0f},
    // The chicken (ChickenEntity: 4 health, speed 0.25, 0.92 of its height for the eyes) never fights: it carries a jockey.
    // Its damage is 0 and its egg colours (10592673, 16711680) only name a sprite nobody uses.
    {"chicken",         4,   0,   0.25f, 16,   0,   0.4f, 0.7f,  0.644f, 1.0f,   10592673, 16711680, 0.25f, 0.6f, 75, 0.0f, 0.4f,  1.0f},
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
    float stretchXZ = 1.0f, stretchY = 1.0f;  // the creeper's swell (CreeperRenderer.scale)
    float modelShiftY = 0.0f;  // blocks down, inside the model's own space (GhastModel.render's translate 0.6)
    float partScale = 1.0f;    // a part group's own scale and drop, applied before the renderer's (BipedModel.young)
    float partShiftY = 0.0f;
};

// A point in model space (blocks, y down) to grid space: LivingRenderer's scale(-1, -1, 1), the renderer's
// scale and translate(0, -1.501, 0), then the death topple and the body's yaw.
V3 placeModelPoint(V3 m, const Placement& pl) {
    m.y += pl.modelShiftY;
    m = {-m.x * pl.scale * pl.stretchXZ, (1.501f - m.y) * pl.scale * pl.stretchY, m.z * pl.scale * pl.stretchXZ};
    if (pl.deathAngle != 0.0f) m = rotateRad(m, Axis::Z, pl.deathAngle * kDegToRad);
    m = rotateRad(m, Axis::Y, (180.0f - pl.bodyYaw) * kDegToRad);
    m.y += pl.yOffset;
    return {static_cast<float>(pl.position.x) + m.x, static_cast<float>(pl.position.y) + m.y, static_cast<float>(pl.position.z) + m.z};
}

// `chain` is the part and its parents, outermost first (RendererModel.addChild): each applies its
// own rotation and offset inside its parent's.
void appendCuboid(const Cuboid& c, const Part* const* chain, int chainLength, const Placement& pl, std::vector<Quad>& out) {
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
            for (int k = chainLength - 1; k >= 0; --k) {
                const Part& part = *chain[k];
                m = rotateRad(m, Axis::X, part.xRot);
                m = rotateRad(m, Axis::Y, part.yRot);
                m = rotateRad(m, Axis::Z, part.zRot);
                m = {m.x + part.x * kPx, m.y + part.y * kPx, m.z + part.z * kPx};
            }
            m.y += pl.partShiftY;  // glScale, then glTranslate: the point is translated first, then scaled
            m = {m.x * pl.partScale, m.y * pl.partScale, m.z * pl.partScale};
            world[i] = placeModelPoint(m, pl);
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

void appendCuboid(const Cuboid& c, const Part& part, const Placement& pl, std::vector<Quad>& out) {
    const Part* chain[1] = {&part};
    appendCuboid(c, chain, 1, pl, out);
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
// SkeletonModel swaps in 2-pixel-thin arms and legs.
// BipedModel.young (a baby): the head drawn at 0.75 scale, dropped a block, over a body and limbs at half size.
void appendBiped(const Biped& b, const Placement& adult, std::vector<Quad>& out, bool skeletonLimbs = false, bool baby = false) {
    Placement pl = adult, head = adult;
    if (baby) {
        head.partScale = 0.75f;
        head.partShiftY = 1.0f;
        pl.partScale = 0.5f;
        pl.partShiftY = 1.5f;
    }
    appendCuboid({0, 0, -4, -8, -4, 8, 8, 8, 0.0f, false}, b.head, head, out);
    appendCuboid({32, 0, -4, -8, -4, 8, 8, 8, 0.5f, false}, b.hat, head, out);  // vanilla draws it with the body; it's blank on a zombie
    appendCuboid({16, 16, -4, 0, -2, 8, 12, 4, 0.0f, false}, b.body, pl, out);
    if (skeletonLimbs) {
        appendCuboid({40, 16, -1, -2, -1, 2, 12, 2, 0.0f, false}, b.rightArm, pl, out);
        appendCuboid({40, 16, -1, -2, -1, 2, 12, 2, 0.0f, true}, b.leftArm, pl, out);
        appendCuboid({0, 16, -1, 0, -1, 2, 12, 2, 0.0f, false}, b.rightLeg, pl, out);
        appendCuboid({0, 16, -1, 0, -1, 2, 12, 2, 0.0f, true}, b.leftLeg, pl, out);
        return;
    }
    appendCuboid({40, 16, -3, -2, -2, 4, 12, 4, 0.0f, false}, b.rightArm, pl, out);
    appendCuboid({40, 16, -1, -2, -2, 4, 12, 4, 0.0f, true}, b.leftArm, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 12, 4, 0.0f, false}, b.rightLeg, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 12, 4, 0.0f, true}, b.leftLeg, pl, out);
}

// --- Held weapons (HeldItemLayer.renderArmWithItem + the item model's thirdperson_righthand display) ---
struct ItemDisplay {
    float rx, ry, rz;  // degrees
    float tx, ty, tz;  // pixels
    float scale;
};
constexpr ItemDisplay kHandheldThirdPerson{0, -90, 55, 0, 4.0f, 0.5f, 0.85f};    // item/handheld.json
constexpr ItemDisplay kBowThirdPerson{-80, 260, -40, -1, -2, 2.5f, 0.9f};        // item/bow.json

// The item in the right hand. `handOffsetX` is SkeletonModel.translateToHand's 1-pixel nudge outward.
void appendHeldItem(Texture texture, const ItemDisplay& d, const Part& arm, float handOffsetX, const Placement& pl,
                    std::vector<Quad>& out) {
    constexpr float kPx = 0.0625f;
    std::vector<Quad> item;
    appendItemSpriteQuads(texture, item);
    const BlockPos block = BlockPos::containing(pl.position);
    for (Quad q : item) {
        V3 world[4];
        for (int i = 0; i < 4; ++i) {
            V3 m{q.v[i].x - 0.5f, q.v[i].y - 0.5f, q.v[i].z - 0.5f};  // ItemRenderer centres the model
            // ItemCameraTransforms.apply: scale, then Quaternion(rotX, rotY, rotZ), which turns a point about
            // Z first, then Y, then X; then translate.
            m = {m.x * d.scale, m.y * d.scale, m.z * d.scale};
            m = rotateRad(m, Axis::Z, d.rz * kDegToRad);
            m = rotateRad(m, Axis::Y, d.ry * kDegToRad);
            m = rotateRad(m, Axis::X, d.rx * kDegToRad);
            m = {m.x + d.tx * kPx, m.y + d.ty * kPx, m.z + d.tz * kPx};
            // HeldItemLayer: into the hand.
            m = {m.x + kPx, m.y + 0.125f, m.z - 0.625f};
            m = rotateRad(m, Axis::Y, kPi);
            m = rotateRad(m, Axis::X, -kPi / 2.0f);
            // translateToHand: the arm's own rotation and pivot.
            m = rotateRad(m, Axis::X, arm.xRot);
            m = rotateRad(m, Axis::Y, arm.yRot);
            m = rotateRad(m, Axis::Z, arm.zRot);
            m = {m.x + (arm.x + handOffsetX) * kPx, m.y + arm.y * kPx, m.z + arm.z * kPx};
            world[i] = placeModelPoint(m, pl);
            q.v[i].x = world[i].x;
            q.v[i].y = world[i].y;
            q.v[i].z = world[i].z;
        }
        q.color = DyeColor::White;
        q.face = nearestFace(world);
        q.shade = faceShade(q.face);
        q.cutout = true;
        q.doubleSided = true;
        q.block = block;
        out.push_back(q);
    }
}

// --- SkeletonModel ---
// The bow pose (BipedModel's BOW_AND_ARROW) while it has a target; the wither skeleton's sword arms
// (SkeletonModel.setupAnim's aggressive, no-bow branch) while it fights.
void appendSkeleton(const MobPose& pose, bool withBow, const Placement& pl, std::vector<Quad>& out) {
    Biped b = bipedSetupAnim(pose);
    b.rightLeg.x = -2.0f;
    b.leftLeg.x = 2.0f;
    if (withBow && pose.aggressive) {
        b.rightArm.yRot = -0.1f + b.head.yRot;
        b.leftArm.yRot = 0.1f + b.head.yRot + 0.4f;
        b.rightArm.xRot = -kPi / 2.0f + b.head.xRot;
        b.leftArm.xRot = -kPi / 2.0f + b.head.xRot;
    } else if (!withBow && pose.aggressive) {
        const float a = pose.attackAnim;
        const float f = std::sin(a * kPi);
        const float f1 = std::sin((1.0f - (1.0f - a) * (1.0f - a)) * kPi);
        b.rightArm.zRot = 0.0f;
        b.leftArm.zRot = 0.0f;
        b.rightArm.yRot = -(0.1f - f * 0.6f);
        b.leftArm.yRot = 0.1f - f * 0.6f;
        b.rightArm.xRot = -kPi / 2.0f - (f * 1.2f - f1 * 0.4f);
        b.leftArm.xRot = -kPi / 2.0f - (f * 1.2f - f1 * 0.4f);
        b.rightArm.zRot += std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
        b.leftArm.zRot -= std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
        b.rightArm.xRot += std::sin(pose.ageInTicks * 0.067f) * 0.05f;
        b.leftArm.xRot -= std::sin(pose.ageInTicks * 0.067f) * 0.05f;
    }
    appendBiped(b, pl, out, true);
    if (withBow) {
        // bow.json's pulling overrides: pull = ticks drawn / 20; >= 0.65 and >= 0.9 switch sprites.
        Texture t = Texture::ItemBow;
        if (pose.drawTicks >= 0.0f) {
            const float pull = pose.drawTicks * kMobBowDrawSpeedMultiplier / 20.0f;
            t = pull >= 0.9f ? Texture::ItemBowPulling2 : pull >= 0.65f ? Texture::ItemBowPulling1 : Texture::ItemBowPulling0;
        }
        appendHeldItem(t, kBowThirdPerson, b.rightArm, 1.0f, pl, out);
    } else {
        appendHeldItem(Texture::ItemStoneSword, kHandheldThirdPerson, b.rightArm, 1.0f, pl, out);
    }
}

// --- CreeperModel ---
void appendCreeper(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Part head, body, leg0, leg1, leg2, leg3;
    head.y = 6;
    head.yRot = pose.headYaw * kDegToRad;
    head.xRot = pose.headPitch * kDegToRad;
    body.y = 6;
    const float ls = pose.limbSwing * 0.6662f, la = pose.limbSwingAmount;
    leg0.x = -2; leg0.y = 18; leg0.z = 4;  leg0.xRot = std::cos(ls) * 1.4f * la;
    leg1.x = 2;  leg1.y = 18; leg1.z = 4;  leg1.xRot = std::cos(ls + kPi) * 1.4f * la;
    leg2.x = -2; leg2.y = 18; leg2.z = -4; leg2.xRot = std::cos(ls + kPi) * 1.4f * la;
    leg3.x = 2;  leg3.y = 18; leg3.z = -4; leg3.xRot = std::cos(ls) * 1.4f * la;
    appendCuboid({0, 0, -4, -8, -4, 8, 8, 8, 0.0f, false}, head, pl, out);
    appendCuboid({16, 16, -4, 0, -2, 8, 12, 4, 0.0f, false}, body, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 6, 4, 0.0f, false}, leg0, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 6, 4, 0.0f, false}, leg1, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 6, 4, 0.0f, false}, leg2, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 6, 4, 0.0f, false}, leg3, pl, out);
}

// --- IllagerModel (the vindicator) ---
// Arms folded (CROSSED) until it's after someone; then ATTACKING, axe raised in the right hand.
void appendVindicator(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Part head, nose, body, arms, armsLeft, leftLeg, rightLeg, rightArm, leftArm;
    head.yRot = pose.headYaw * kDegToRad;
    head.xRot = pose.headPitch * kDegToRad;
    nose.y = -2;
    arms.y = 3; arms.z = -1; arms.xRot = -0.75f;
    leftLeg.x = -2; leftLeg.y = 12;
    rightLeg.x = 2; rightLeg.y = 12;
    rightArm.x = -5; rightArm.y = 2;
    leftArm.x = 5; leftArm.y = 2;
    const float ls = pose.limbSwing * 0.6662f, la = pose.limbSwingAmount;
    rightArm.xRot = std::cos(ls + kPi) * 2.0f * la * 0.5f;
    leftArm.xRot = std::cos(ls) * 2.0f * la * 0.5f;
    leftLeg.xRot = std::cos(ls) * 1.4f * la * 0.5f;
    rightLeg.xRot = std::cos(ls + kPi) * 1.4f * la * 0.5f;
    const bool attacking = pose.aggressive;
    if (attacking) {
        const float a = pose.attackAnim, age = pose.ageInTicks;
        const float f = std::sin(a * kPi);
        const float f1 = std::sin((1.0f - (1.0f - a) * (1.0f - a)) * kPi);
        rightArm.zRot = 0.0f;
        leftArm.zRot = 0.0f;
        rightArm.yRot = kPi / 20.0f;
        leftArm.yRot = -kPi / 20.0f;
        rightArm.xRot = -1.8849558f + std::cos(age * 0.09f) * 0.15f + f * 2.2f - f1 * 0.4f;
        leftArm.xRot = std::cos(age * 0.19f) * 0.5f + f * 1.2f - f1 * 0.4f;
        rightArm.zRot += std::cos(age * 0.09f) * 0.05f + 0.05f;
        leftArm.zRot -= std::cos(age * 0.09f) * 0.05f + 0.05f;
        rightArm.xRot += std::sin(age * 0.067f) * 0.05f;
        leftArm.xRot -= std::sin(age * 0.067f) * 0.05f;
    }
    const Part* noseChain[2] = {&head, &nose};
    const Part* armsLeftChain[2] = {&arms, &armsLeft};
    appendCuboid({0, 0, -4, -10, -4, 8, 10, 8, 0.0f, false}, head, pl, out);
    appendCuboid({24, 0, -1, -1, -6, 2, 4, 2, 0.0f, false}, noseChain, 2, pl, out);
    appendCuboid({16, 20, -4, 0, -3, 8, 12, 6, 0.0f, false}, body, pl, out);
    appendCuboid({0, 38, -4, 0, -3, 8, 18, 6, 0.5f, false}, body, pl, out);
    appendCuboid({0, 22, -2, 0, -2, 4, 12, 4, 0.0f, false}, leftLeg, pl, out);
    appendCuboid({0, 22, -2, 0, -2, 4, 12, 4, 0.0f, true}, rightLeg, pl, out);
    if (!attacking) {
        appendCuboid({44, 22, -8, -2, -2, 4, 8, 4, 0.0f, false}, arms, pl, out);
        appendCuboid({44, 22, 4, -2, -2, 4, 8, 4, 0.0f, true}, armsLeftChain, 2, pl, out);
        appendCuboid({40, 38, -4, 2, -2, 8, 4, 4, 0.0f, false}, arms, pl, out);
    } else {
        appendCuboid({40, 46, -3, -2, -2, 4, 12, 4, 0.0f, false}, rightArm, pl, out);
        appendCuboid({40, 46, -1, -2, -2, 4, 12, 4, 0.0f, true}, leftArm, pl, out);
        // VindicatorRenderer's HeldItemLayer: the axe only while aggressive.
        appendHeldItem(Texture::ItemIronAxe, kHandheldThirdPerson, rightArm, 0.0f, pl, out);
    }
}

// --- EndermanModel (a HumanoidModel with a yOffset of -14 and 30-pixel limbs) ---
// While aggressive it screams (isCreepy): the head lifts 5 pixels and its jaw (the hat box, texture row 16) stays.
void appendEnderman(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Biped b = bipedSetupAnim(pose);
    const float shift = -14.0f;
    b.head.y = -13.0f;
    b.body.y = shift;
    b.rightArm.y = b.leftArm.y = -12.0f;
    b.rightLeg.x = -2.0f; b.leftLeg.x = 2.0f;
    b.rightLeg.y = b.leftLeg.y = -5.0f;
    b.rightLeg.z = b.leftLeg.z = 0.0f;
    auto clampSwing = [](float& a) {
        a *= 0.5f;
        a = a < -0.4f ? -0.4f : a > 0.4f ? 0.4f : a;
    };
    clampSwing(b.rightArm.xRot); clampSwing(b.leftArm.xRot);
    clampSwing(b.rightLeg.xRot); clampSwing(b.leftLeg.xRot);
    Part hat;
    if (pose.aggressive) {
        b.head.y -= 5.0f;
        hat.y = 5.0f;
    }
    const Part* hatChain[2] = {&b.head, &hat};
    appendCuboid({0, 0, -4, -8, -4, 8, 8, 8, 0.0f, false}, b.head, pl, out);
    appendCuboid({0, 16, -4, -8, -4, 8, 8, 8, -0.5f, false}, hatChain, 2, pl, out);
    appendCuboid({32, 16, -4, 0, -2, 8, 12, 4, 0.0f, false}, b.body, pl, out);
    appendCuboid({56, 0, -1, -2, -1, 2, 30, 2, 0.0f, false}, b.rightArm, pl, out);
    appendCuboid({56, 0, -1, -2, -1, 2, 30, 2, 0.0f, true}, b.leftArm, pl, out);
    appendCuboid({56, 0, -1, 0, -1, 2, 30, 2, 0.0f, false}, b.rightLeg, pl, out);
    appendCuboid({56, 0, -1, 0, -1, 2, 30, 2, 0.0f, true}, b.leftLeg, pl, out);
}

// --- MagmaCubeModel: eight 1-pixel slices stacked into an 8x8x8 cube, with a 4-pixel core ---
// Drawn at the cube's size (AbstractCubeMobRenderer.applySizeAndSquish, without the squish).
void appendMagmaCube(const Placement& pl, std::vector<Quad>& out) {
    const Part root;
    for (int i = 0; i < 8; ++i) {
        int u = 0, v = 0;
        if (i > 0 && i < 4) v += 9 * i;
        else if (i > 3) { u = 32; v += 9 * i - 36; }
        appendCuboid({u, v, -4, static_cast<float>(16 + i), -4, 8, 1, 8, 0.0f, false}, root, pl, out);
    }
    appendCuboid({24, 40, -2, 18, -2, 4, 4, 4, 0.0f, false}, root, pl, out);
}

// --- AdultPiglinModel (the piglin brute) ---
// Standing, the arms hang; while aggressive the golden axe is held high (PiglinModel.holdWeaponHigh) and swings down
// (AnimationUtils.swingWeaponDown). The ears flap (AbstractPiglinModel.setupAnim).
void appendPiglinBrute(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Biped b = bipedSetupAnim(pose);
    const float ls = pose.limbSwing, la = pose.limbSwingAmount;
    const float freq = pose.ageInTicks * 0.1f + ls * 0.5f, amp = 0.08f + la * 0.4f;
    Part leftEar, rightEar;
    leftEar.x = 4.5f; leftEar.y = -6.0f; leftEar.zRot = -kPi / 6.0f - std::cos(freq * 1.2f) * amp;
    rightEar.x = -4.5f; rightEar.y = -6.0f; rightEar.zRot = kPi / 6.0f + std::cos(freq) * amp;
    if (pose.aggressive) {
        const float a = pose.attackAnim, age = pose.ageInTicks;
        if (a > 0.0f) {
            const float f = std::sin(a * kPi);
            const float f1 = std::sin((1.0f - (1.0f - a) * (1.0f - a)) * kPi);
            b.rightArm.zRot = 0.0f;
            b.leftArm.zRot = 0.0f;
            b.rightArm.yRot = kPi / 20.0f;
            b.leftArm.yRot = -kPi / 20.0f;
            b.rightArm.xRot = -1.8849558f + std::cos(age * 0.09f) * 0.15f + f * 2.2f - f1 * 0.4f;
            b.leftArm.xRot = std::cos(age * 0.19f) * 0.5f + f * 1.2f - f1 * 0.4f;
            b.rightArm.zRot += std::cos(age * 0.09f) * 0.05f + 0.05f;
            b.leftArm.zRot -= std::cos(age * 0.09f) * 0.05f + 0.05f;
            b.rightArm.xRot += std::sin(age * 0.067f) * 0.05f;
            b.leftArm.xRot -= std::sin(age * 0.067f) * 0.05f;
        } else {
            b.rightArm.xRot = -1.8f;
        }
    }
    const Part* leftEarChain[2] = {&b.head, &leftEar};
    const Part* rightEarChain[2] = {&b.head, &rightEar};
    appendCuboid({0, 0, -5, -8, -4, 10, 8, 8, 0.0f, false}, b.head, pl, out);
    appendCuboid({31, 1, -2, -4, -5, 4, 4, 1, 0.0f, false}, b.head, pl, out);
    appendCuboid({2, 4, 2, -2, -5, 1, 2, 1, 0.0f, false}, b.head, pl, out);
    appendCuboid({2, 0, -3, -2, -5, 1, 2, 1, 0.0f, false}, b.head, pl, out);
    appendCuboid({51, 6, 0, 0, -2, 1, 5, 4, 0.0f, false}, leftEarChain, 2, pl, out);
    appendCuboid({39, 6, -1, 0, -2, 1, 5, 4, 0.0f, false}, rightEarChain, 2, pl, out);
    appendCuboid({16, 16, -4, 0, -2, 8, 12, 4, 0.0f, false}, b.body, pl, out);
    appendCuboid({40, 16, -3, -2, -2, 4, 12, 4, 0.0f, false}, b.rightArm, pl, out);
    appendCuboid({32, 48, -1, -2, -2, 4, 12, 4, 0.0f, false}, b.leftArm, pl, out);
    appendCuboid({0, 16, -2, 0, -2, 4, 12, 4, 0.0f, false}, b.rightLeg, pl, out);
    appendCuboid({16, 48, -2, 0, -2, 4, 12, 4, 0.0f, false}, b.leftLeg, pl, out);
    appendHeldItem(Texture::ItemGoldenAxe, kHandheldThirdPerson, b.rightArm, 0.0f, pl, out);
}

// --- RavagerModel ---
// RavagerModel.triangleWave.
float triangleWave(float x, float period) {
    return (std::fabs(std::fmod(x, period) - period * 0.5f) - period * 0.25f) / (period * 0.25f);
}

void appendRavager(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Part neck, head, hornR, hornL, mouth, body, leg0, leg1, leg2, leg3;
    // setupAnim.
    head.x = 0; head.y = 16; head.z = -17;
    head.xRot = pose.headPitch * kDegToRad;
    head.yRot = pose.headYaw * kDegToRad;
    hornR.x = -10; hornR.y = -14; hornR.z = -8; hornR.xRot = 1.0995574f;
    hornL.x = 8; hornL.y = -14; hornL.z = -8; hornL.xRot = 1.0995574f;
    mouth.x = 0; mouth.y = -2; mouth.z = 2;
    body.x = 0; body.y = 1; body.z = 2; body.xRot = kPi / 2.0f;
    const float legSwing = 0.4f * pose.limbSwingAmount, ls = pose.limbSwing * 0.6662f;
    leg0.x = -8; leg0.y = -13; leg0.z = 18; leg0.xRot = std::cos(ls) * legSwing;
    leg1.x = 8;  leg1.y = -13; leg1.z = 18; leg1.xRot = std::cos(ls + kPi) * legSwing;
    leg2.x = -8; leg2.y = -13; leg2.z = -5; leg2.xRot = std::cos(ls + kPi) * legSwing;
    leg3.x = 8;  leg3.y = -13; leg3.z = -5; leg3.xRot = std::cos(ls) * legSwing;

    // prepareMobModel: the neck lunges and the jaw opens for a bite; stunned, the head hangs and
    // shakes; roaring, the jaw opens wide.
    const bool stunned = pose.stunnedTicks > 0.0f;
    neck.xRot = stunned ? 0.21991149f : 0.0f;
    if (pose.attackTicks > 0.0f) {
        const float t = pose.attackTicks;
        const float wave = (1.0f + triangleWave(t, 10.0f)) * 0.5f;
        const float lunge = wave * wave * wave * 12.0f;
        neck.z = -6.5f + lunge;
        neck.y = -7.0f - lunge * std::sin(neck.xRot);
        if (t > 5.0f) mouth.xRot = std::sin((t - 4.0f) / 4.0f) * kPi * 0.4f;
        else mouth.xRot = (kPi / 20.0f) * std::sin(kPi * t / 10.0f);
    } else {
        neck.x = 0.0f;
        neck.y = -7.0f + std::sin(neck.xRot);
        neck.z = 5.5f;
        mouth.xRot = kPi * (stunned ? 0.05f : 0.01f);
        if (stunned) {
            neck.x = static_cast<float>(std::sin(pose.stunnedTicks / 40.0 * 10.0)) * 3.0f;
        } else if (pose.roarTicks > 0.0f) {
            mouth.xRot = (kPi / 2.0f) * std::sin((20.0f - pose.roarTicks) / 20.0f * kPi * 0.25f);
        }
    }

    const Part* neckChain[1] = {&neck};
    const Part* headChain[2] = {&neck, &head};
    const Part* hornRChain[3] = {&neck, &head, &hornR};
    const Part* hornLChain[3] = {&neck, &head, &hornL};
    const Part* mouthChain[3] = {&neck, &head, &mouth};
    appendCuboid({68, 73, -5, -1, -18, 10, 10, 18, 0.0f, false}, neckChain, 1, pl, out);
    appendCuboid({0, 0, -8, -20, -14, 16, 20, 16, 0.0f, false}, headChain, 2, pl, out);
    appendCuboid({0, 0, -2, -6, -18, 4, 8, 4, 0.0f, false}, headChain, 2, pl, out);
    appendCuboid({74, 55, 0, -14, -2, 2, 14, 4, 0.0f, false}, hornRChain, 3, pl, out);
    appendCuboid({74, 55, 0, -14, -2, 2, 14, 4, 0.0f, true}, hornLChain, 3, pl, out);
    appendCuboid({0, 36, -8, 0, -16, 16, 3, 16, 0.0f, false}, mouthChain, 3, pl, out);
    appendCuboid({0, 55, -7, -10, -7, 14, 16, 20, 0.0f, false}, body, pl, out);
    appendCuboid({0, 91, -6, 6, -7, 12, 13, 18, 0.0f, false}, body, pl, out);
    appendCuboid({96, 0, -4, 0, -4, 8, 37, 8, 0.0f, false}, leg0, pl, out);
    appendCuboid({96, 0, -4, 0, -4, 8, 37, 8, 0.0f, true}, leg1, pl, out);
    appendCuboid({64, 0, -4, 0, -4, 8, 37, 8, 0.0f, false}, leg2, pl, out);
    appendCuboid({64, 0, -4, 0, -4, 8, 37, 8, 0.0f, true}, leg3, pl, out);
}

// --- ChickenModel ---
// Wings stay folded: ChickenRenderer's bob is 0 while it's on the ground, which it always is here.
void appendChicken(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Part head, beak, redThing, body, leg0, leg1, wing0, wing1;
    head.y = beak.y = redThing.y = 15.0f;
    head.z = beak.z = redThing.z = -4.0f;
    head.xRot = beak.xRot = redThing.xRot = pose.headPitch * kDegToRad;
    head.yRot = beak.yRot = redThing.yRot = pose.headYaw * kDegToRad;
    body.y = 16.0f;
    body.xRot = kPi / 2.0f;
    const float ls = pose.limbSwing * 0.6662f, la = pose.limbSwingAmount;
    leg0.x = -2.0f; leg0.y = 19.0f; leg0.z = 1.0f;
    leg0.xRot = std::cos(ls) * 1.4f * la;
    leg1.x = 1.0f; leg1.y = 19.0f; leg1.z = 1.0f;
    leg1.xRot = std::cos(ls + kPi) * 1.4f * la;
    wing0.x = -4.0f; wing0.y = 13.0f;
    wing1.x = 4.0f; wing1.y = 13.0f;
    appendCuboid({0, 0, -2, -6, -2, 4, 6, 3, 0.0f, false}, head, pl, out);
    appendCuboid({14, 0, -2, -4, -4, 4, 2, 2, 0.0f, false}, beak, pl, out);
    appendCuboid({14, 4, -1, -2, -3, 2, 2, 2, 0.0f, false}, redThing, pl, out);
    appendCuboid({0, 9, -3, -4, -3, 6, 8, 6, 0.0f, false}, body, pl, out);
    appendCuboid({26, 0, -1, 0, -3, 3, 5, 3, 0.0f, false}, leg0, pl, out);
    appendCuboid({26, 0, -1, 0, -3, 3, 5, 3, 0.0f, false}, leg1, pl, out);
    appendCuboid({24, 13, 0, 0, -3, 1, 4, 6, 0.0f, false}, wing0, pl, out);
    appendCuboid({24, 13, -1, 0, -3, 1, 4, 6, 0.0f, false}, wing1, pl, out);
}

// --- GhastModel ---
// A 16-pixel cube with nine tentacles hanging from its underside, their lengths from Random(1660), swaying.
void appendGhast(const MobPose& pose, const Placement& pl, std::vector<Quad>& out) {
    Part body;
    body.y = 8.0f;
    appendCuboid({0, 0, -8, -8, -8, 16, 16, 16, 0.0f, false}, body, pl, out);
    JavaRandom random(1660);
    for (int i = 0; i < 9; ++i) {
        Part t;
        t.x = ((static_cast<float>(i % 3) - static_cast<float>(i / 3 % 2) * 0.5f + 0.25f) / 2.0f * 2.0f - 1.0f) * 5.0f;
        t.z = (static_cast<float>(i / 3) / 2.0f * 2.0f - 1.0f) * 5.0f;
        t.y = 15.0f;
        t.xRot = 0.2f * std::sin(pose.ageInTicks * 0.3f + static_cast<float>(i)) + 0.4f;
        const int length = random.nextInt(7) + 8;
        appendCuboid({0, 0, -1, 0, -1, 2, length, 2, 0.0f, false}, t, pl, out);
    }
}

// --- WitherModel ---
// Three heads on a spine and ribcage that sway; `inflate` draws it again 0.5 bigger for the shield.
void appendWitherModel(const MobPose& pose, float inflate, const Placement& pl, std::vector<Quad>& out) {
    const float c = std::cos(pose.ageInTicks * 0.1f);
    Part spine, ribs, tail, head0, head1, head2;
    ribs.x = -2.0f; ribs.y = 6.9f; ribs.z = -0.5f;
    ribs.xRot = (0.065f + 0.05f * c) * kPi;
    tail.x = -2.0f;
    tail.y = 6.9f + std::cos(ribs.xRot) * 10.0f;
    tail.z = -0.5f + std::sin(ribs.xRot) * 10.0f;
    tail.xRot = (0.265f + 0.1f * c) * kPi;
    head0.yRot = pose.headYaw * kDegToRad;
    head0.xRot = pose.headPitch * kDegToRad;
    head1.x = -8.0f; head1.y = 4.0f;
    head1.yRot = pose.sideHeadYaw[0] * kDegToRad;
    head1.xRot = pose.sideHeadPitch[0] * kDegToRad;
    head2.x = 10.0f; head2.y = 4.0f;
    head2.yRot = pose.sideHeadYaw[1] * kDegToRad;
    head2.xRot = pose.sideHeadPitch[1] * kDegToRad;
    appendCuboid({0, 0, -4, -4, -4, 8, 8, 8, inflate, false}, head0, pl, out);
    appendCuboid({32, 0, -4, -4, -4, 6, 6, 6, inflate, false}, head1, pl, out);
    appendCuboid({32, 0, -4, -4, -4, 6, 6, 6, inflate, false}, head2, pl, out);
    appendCuboid({0, 16, -10, 3.9f, -0.5f, 20, 3, 3, inflate, false}, spine, pl, out);
    appendCuboid({0, 22, 0, 0, 0, 3, 10, 3, inflate, false}, ribs, pl, out);
    appendCuboid({24, 22, -4, 1.5f, 0.5f, 11, 2, 2, inflate, false}, ribs, pl, out);
    appendCuboid({24, 22, -4, 4.0f, 0.5f, 11, 2, 2, inflate, false}, ribs, pl, out);
    appendCuboid({24, 22, -4, 6.5f, 0.5f, 11, 2, 2, inflate, false}, ribs, pl, out);
    appendCuboid({12, 22, 0, 0, 0, 3, 6, 3, inflate, false}, tail, pl, out);
}

// WitherRenderer: scale 2, smaller while it spawns (half size at the start, growing over the 220 ticks).
float witherScale(float invulnerableTicks) {
    return 2.0f - (invulnerableTicks > 0.0f ? invulnerableTicks / 220.0f * 0.5f : 0.0f);
}

}  // namespace

const MobStats& mobStats(MobType type) {
    const int i = static_cast<int>(type);
    return kMobStats[i >= 0 && i < static_cast<int>(MobType::Total) ? i : 0];
}

MobStats mobStatsFor(MobType type, int cubeSize) {
    MobStats s = mobStats(type);
    if (type != MobType::MagmaCube) return s;
    s.maxHealth = magmaCubeMaxHealth(cubeSize);
    s.attackDamage = magmaCubeDamage(cubeSize);
    s.movementSpeed = s.targetSpeed = magmaCubeSpeed(cubeSize);
    s.armor = magmaCubeArmor(cubeSize);
    s.width = s.height = magmaCubeWidth(cubeSize);
    s.reachWidth = s.width * 0.5f;  // it hurts by touch (AbstractCubeMob.dealDamage), not from a spear's length away
    s.eyeHeight = 0.325f * static_cast<float>(cubeSize);
    s.renderScale = static_cast<float>(cubeSize);
    return s;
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

float mobBowPowerForTime(int ticksDrawn) {
    return bowPowerForTime(ticksDrawn, kMobBowDrawSpeedMultiplier);
}
static_assert(BowBrain::kDrawTicks * kMobBowDrawSpeedMultiplier >= 20.0f, "a skeleton's draw must reach full power");

BowBrain::Result BowBrain::tick(double distSqr, bool canSee, float rollA, float rollB, int attackInterval) {
    Result r;
    // LivingEntity.updatingUsingItem runs before the goals: one more tick of the draw.
    if (useTicks >= 0) ++useTicks;
    const bool seen = seeTime > 0;
    if (canSee != seen) seeTime = 0;
    if (canSee) ++seeTime; else --seeTime;

    const double radiusSqr = static_cast<double>(kAttackRadius) * kAttackRadius;
    if (distSqr <= radiusSqr && seeTime >= 20) {
        ++strafingTime;  // getNavigation().stop()
    } else {
        r.moveToTarget = true;
        strafingTime = -1;
    }
    if (strafingTime >= 20) {
        if (rollA < 0.3f) strafingClockwise = !strafingClockwise;
        if (rollB < 0.3f) strafingBackwards = !strafingBackwards;
        strafingTime = 0;
    }
    if (strafingTime > -1) {
        if (distSqr > radiusSqr * 0.75) strafingBackwards = false;
        else if (distSqr < radiusSqr * 0.25) strafingBackwards = true;
        r.strafe = true;
        r.strafeForward = strafingBackwards ? -0.5f : 0.5f;
        r.strafeRight = strafingClockwise ? 0.5f : -0.5f;
    }

    if (useTicks >= 0) {
        if (!canSee && seeTime < -60) {
            useTicks = -1;  // stopUsingItem
        } else if (canSee && useTicks >= kDrawTicks) {
            r.shoot = true;
            r.power = mobBowPowerForTime(useTicks);
            useTicks = -1;
            attackTime = attackInterval;
        }
    } else if (--attackTime <= 0 && seeTime >= -60) {
        useTicks = 0;  // startUsingItem
    }
    return r;
}

void BowBrain::stop() {
    seeTime = 0;
    attackTime = -1;
    useTicks = -1;
    strafingTime = -1;
}

Vec3d skeletonArrowVelocity(const Vec3d& from, const Vec3d& targetFeet, double targetHeight, JavaRandom& random) {
    const double dx = targetFeet.x - from.x;
    const double dy = targetFeet.y + targetHeight / 3.0 - from.y;
    const double dz = targetFeet.z - from.z;
    const double horizontal = std::sqrt(dx * dx + dz * dz);
    // AbstractArrowEntity.shoot(x, y + horizontal * 0.2, z, 1.6, 6): normalise, scatter, scale.
    double x = dx, y = dy + horizontal * 0.2, z = dz;
    const double len = std::sqrt(x * x + y * y + z * z);
    if (len > 0.0) { x /= len; y /= len; z /= len; }
    constexpr double kInaccuracy = 6.0, kVelocity = 1.6;
    x += random.nextGaussian() * 0.0075 * kInaccuracy;
    y += random.nextGaussian() * 0.0075 * kInaccuracy;
    z += random.nextGaussian() * 0.0075 * kInaccuracy;
    return Vec3d{x * kVelocity, y * kVelocity, z * kVelocity};
}

double skeletonArrowBaseDamage(float power, JavaRandom& random) {
    return power * 2.0 + random.nextGaussian() * 0.25 + 2 * 0.11;
}

CreeperBrain::Result CreeperBrain::tick(bool hasTarget, double distSqr, bool canSee, int speed) {
    Result r;
    // CreeperEntity.tick: the fuse moves by the direction the goal set last tick.
    oldSwell = swell;
    if (swellDir > 0 && swell == 0) r.primed = true;
    swell += swellDir;
    if (swell < 0) swell = 0;
    if (swell >= kMaxSwell) {
        swell = kMaxSwell;
        r.explode = true;
        return r;
    }
    // CreeperSwellGoal: runs while the fuse is going up or a target is within 3 blocks.
    swelling = swellDir > 0 || (hasTarget && distSqr < 9.0);
    if (swelling) swellDir = (!hasTarget || distSqr > 49.0 || !canSee) ? -speed : speed;
    return r;
}

float CreeperBrain::swellingAt(float partialTick) const {
    return (oldSwell + (swell - oldSwell) * partialTick) / static_cast<float>(kMaxSwell - 2);
}

void creeperSwellScale(float swelling, float& horizontal, float& vertical) {
    const float wobble = 1.0f + std::sin(swelling * 100.0f) * swelling * 0.01f;
    float f = std::min(std::max(swelling, 0.0f), 1.0f);
    f *= f;
    f *= f;
    horizontal = (1.0f + f * 0.4f) * wobble;
    vertical = (1.0f + f * 0.1f) / wobble;
}

float creeperFlashAlpha(float swelling) {
    if (static_cast<int>(swelling * 10.0f) % 2 == 0) return 0.0f;
    int a = static_cast<int>(swelling * 0.2f * 255.0f);
    a = std::min(std::max(a, 0), 255);
    return static_cast<float>(a | 0x30) / 255.0f;  // | 822083583 (0x30FFFFFF): never fainter than 0x30
}

float mobWhiteOverlay(MobType type, const MobPose& pose) {
    return type == MobType::Creeper && pose.deathTicks < 0.0f ? creeperFlashAlpha(pose.swelling) : 0.0f;
}

GhastAttack::Result GhastAttack::tick(bool hasTarget, double distSqr, bool canSee, int rate) {
    Result r;
    if (!hasTarget) {
        chargeTime = 0;  // start() resets it when the goal next runs
        return r;
    }
    if (distSqr < 4096.0 && canSee) {
        const int before = chargeTime;
        chargeTime += rate;  // crossing checks: with rate > 1 the charge can skip 10/20
        if (before < 10 && chargeTime >= 10) r.warn = true;
        if (before < 20 && chargeTime >= 20) {
            r.shoot = true;
            chargeTime = -40;
        }
    } else if (chargeTime > 0) {
        --chargeTime;
    }
    return r;
}

void ghastFireballAim(const Vec3d& feet, float yawDeg, const Vec3d& targetFeet, double targetHeight, Vec3d& from,
                      Vec3d& toward) {
    // Entity.getViewVector with the ghast's yaw (it never pitches).
    const double yaw = yawDeg * kDegToRad;
    const double vx = -std::sin(yaw), vz = std::cos(yaw);
    from = Vec3d{feet.x + vx * 4.0, feet.y + 4.0 / 2.0 + 0.5, feet.z + vz * 4.0};
    toward = Vec3d{targetFeet.x - from.x, targetFeet.y + targetHeight / 2.0 - from.y, targetFeet.z - from.z};
}

WitherBrain::Result WitherBrain::tick(bool hasTarget, double distSqr, bool canSee) {
    (void)distSqr;
    Result r;
    ++tickCount;
    if (invulnerableTicks > 0) {
        const int left = invulnerableTicks - 1;
        if (left <= 0) r.spawnBlast = true;
        invulnerableTicks = left;
        if (tickCount % 10 == 0) r.heal += 10.0f;
        return r;  // DoNothingGoal: no attacks while spawning
    }
    // RangedAttackGoal (1.0, 40, 40, 20): once it has seen its target, a skull every 40 ticks.
    if (hasTarget) {
        seeTime = canSee ? seeTime + 1 : 0;
        if (--attackTime == 0) {
            if (canSee) {
                r.mainShot = true;  // RangedAttackGoal shoots at any range it can see (20 only stops it closing in)
                attackTime = kAttackInterval;
            }
        } else if (attackTime < 0) {
            attackTime = kAttackInterval;
        }
    } else {
        seeTime = 0;
        attackTime = -1;
    }
    if (destroyBlocksTick > 0 && --destroyBlocksTick == 0) r.destroyBlocks = true;
    if (tickCount % 20 == 0) r.heal += 1.0f;
    return r;
}

void WitherBrain::hurt() {
    if (destroyBlocksTick <= 0) destroyBlocksTick = 20;
    idleHeadUpdates[0] += 3;
    idleHeadUpdates[1] += 3;
}

WitherBrain::HeadAction WitherBrain::headTick(int head, bool hasTarget, bool targetUsable, JavaRandom& random) {
    HeadAction a;
    if (invulnerableTicks > 0 || tickCount < nextHeadUpdate[head]) return a;
    nextHeadUpdate[head] = tickCount + 10 + random.nextInt(10);
    // Normal difficulty: an idle head lobs a dangerous skull somewhere near.
    if (idleHeadUpdates[head]++ > 15) {
        a.idleShot = true;
        idleHeadUpdates[head] = 0;
    }
    if (hasTarget) {
        if (!targetUsable) {
            a.dropTarget = true;
        } else {
            a.shoot = true;
            nextHeadUpdate[head] = tickCount + 40 + random.nextInt(20);
            idleHeadUpdates[head] = 0;
        }
    } else {
        a.pickTarget = true;
    }
    return a;
}

Vec3d witherHeadPos(int head, const Vec3d& feet, float bodyYawDeg) {
    if (head <= 0) return Vec3d{feet.x, feet.y + 3.0, feet.z};
    const double f = (bodyYawDeg + 180.0 * (head - 1)) * kDegToRad;
    return Vec3d{feet.x + std::cos(f) * 1.3, feet.y + 2.2, feet.z + std::sin(f) * 1.3};
}

// Each head is read off its model (appendBiped, appendCreeper, appendIllager, appendRavager, appendWither).
int mobHeadBoxes(MobType type, bool baby, MobHeadBox out[3]) {
    if (baby && type == MobType::Zombie) {  // BipedModel.young: a 0.75-scale head on a half-height body
        out[0] = {0, 0, 0.9625, 0.1875, 0.1875, 0.1875};  // its model rises above its hitbox, to 1.15
        return 1;
    }
    const double s = mobStats(type).renderScale;
    switch (type) {
        case MobType::Zombie:
        case MobType::Skeleton:
        case MobType::WitherSkeleton:
            out[0] = {0, 0, 1.75 * s, 0.25 * s, 0.25 * s, 0.25 * s};
            return 1;
        case MobType::Creeper:
            out[0] = {0, 0, 1.375, 0.25, 0.25, 0.25};
            return 1;
        case MobType::Vindicator:
            out[0] = {0, 0, 1.8125 * s, 0.25 * s, 0.25 * s, 0.3125 * s};
            return 1;
        case MobType::Enderman:  // head at y -13 in the model: 2.5625 blocks up
            out[0] = {0, 0, 2.5625, 0.25, 0.25, 0.25};
            return 1;
        case MobType::PiglinBrute:  // 10 wide (the ears and tusks aside)
            out[0] = {0, 0, 1.75, 0.25, 0.3125, 0.25};
            return 1;
        case MobType::Ravager:
            out[0] = {1.09, 0, 1.56, 0.5, 0.5, 0.625};
            return 1;
        case MobType::Wither:  // the model's three heads, drawn at twice its size
            out[0] = {0, 0, 3.0, 0.5, 0.5, 0.5};
            out[1] = {0.125, -1.125, 2.625, 0.4, 0.4, 0.4};
            out[2] = {0.125, 1.125, 2.625, 0.4, 0.4, 0.4};
            return 3;
        default:  // a ghast has no head, and nothing hurts the chicken
            return 0;
    }
}

bool mobHeadHit(MobType type, bool baby, const Vec3d& feet, float bodyYawDeg, const Vec3d& point, double margin) {
    MobHeadBox boxes[3];
    const int n = mobHeadBoxes(type, baby, boxes);
    const double yaw = bodyYawDeg * kDegToRad;
    // Into the body frame: facing (-sin, cos) in x and z, its right-hand side (cos, sin).
    const double dx = point.x - feet.x, dz = point.z - feet.z;
    const double fwd = -std::sin(yaw) * dx + std::cos(yaw) * dz;
    const double side = std::cos(yaw) * dx + std::sin(yaw) * dz;
    const double up = point.y - feet.y;
    for (int i = 0; i < n; ++i) {
        const MobHeadBox& b = boxes[i];
        if (std::fabs(fwd - b.fwd) <= b.halfFwd + margin && std::fabs(side - b.side) <= b.halfSide + margin &&
            std::fabs(up - b.up) <= b.halfUp + margin)
            return true;
    }
    return false;
}

double mobHeadReach(MobType type) {
    MobHeadBox boxes[3];
    const int n = mobHeadBoxes(type, false, boxes);
    double reach = 0.0;
    for (int i = 0; i < n; ++i) reach = std::max(reach, std::fabs(boxes[i].side) + boxes[i].halfSide);
    return reach;
}

Vec3d witherSteer(const Vec3d& velocity, const Vec3d& feet, bool hasTarget, const Vec3d& targetFeet, bool powered) {
    Vec3d v{velocity.x, velocity.y * 0.6, velocity.z};
    if (hasTarget) {
        if (feet.y < targetFeet.y || (!powered && feet.y < targetFeet.y + 5.0)) {
            double dy = std::max(0.0, v.y);
            dy += 0.3 - dy * 0.6;
            v.y = dy;
        }
        const double dx = targetFeet.x - feet.x, dz = targetFeet.z - feet.z;
        if (dx * dx + dz * dz > 9.0) {
            const double len = std::sqrt(dx * dx + dz * dz);
            v.x += dx / len * 0.3 - v.x * 0.6;
            v.z += dz / len * 0.3 - v.z * 0.6;
        }
    }
    return v;
}

Vec3d witherDrag(const Vec3d& velocity, bool onGround) {
    const double friction = onGround ? 0.6 * 0.91 : 0.91;
    return Vec3d{velocity.x * friction, (velocity.y - 0.08) * 0.98, velocity.z * friction};
}

float witherRotlerp(float from, float to, float maxStep) {
    float f = std::fmod(to - from, 360.0f);
    if (f >= 180.0f) f -= 360.0f;
    if (f < -180.0f) f += 360.0f;
    f = std::min(std::max(f, -maxStep), maxStep);
    return from + f;
}

void appendWitherSkullQuads(const Vec3d& pos, float yawDeg, float pitchDeg, bool dangerous, DyeColor team,
                            std::vector<Quad>& out) {
    // The renderer's scale(-1, -1, 1) with no yaw turn or 1.501 drop (placeModelPoint's, undone here).
    Placement pl;
    pl.position = Vec3d{pos.x, pos.y - 0.25, pos.z};
    pl.bodyYaw = 180.0f;
    pl.scale = 1.0f;
    pl.deathAngle = 0.0f;
    pl.yOffset = -1.501f;
    pl.texW = 64;
    pl.texH = 64;
    pl.texture = dangerous ? Texture::WitherInvulnerable : Texture::Wither;
    pl.color = team;
    Part head;
    head.yRot = yawDeg * kDegToRad;
    head.xRot = pitchDeg * kDegToRad;
    appendCuboid({0, 35, -4, -8, -4, 8, 8, 8, 0.0f, false}, head, pl, out);
}

void appendWindChargeQuads(const Vec3d& pos, float ageTicks, std::vector<Quad>& out) {
    // Symmetric about its centre, so the renderer's flip and the 1.501 drop (undone here) don't matter.
    Placement pl;
    pl.position = pos;
    pl.bodyYaw = 180.0f;
    pl.scale = 1.0f;
    pl.deathAngle = 0.0f;
    pl.yOffset = -1.501f;
    pl.texW = 64;
    pl.texH = 32;
    pl.texture = Texture::WindCharge;
    pl.color = DyeColor::White;
    // WindChargeModel.setupAnim: the swirl turns one way and the core the other.
    Part wind, core;
    wind.yRot = ageTicks * 16.0f * kDegToRad;
    core.yRot = -wind.yRot;
    const size_t first = out.size();
    appendCuboid({15, 20, -4, -1, -4, 8, 2, 8, 0.0f, false}, wind, pl, out);
    appendCuboid({0, 9, -3, -2, -3, 6, 4, 6, 0.0f, false}, wind, pl, out);
    appendCuboid({0, 0, -2, -2, -2, 4, 4, 4, 0.0f, false}, core, pl, out);
    // RenderTypes.breezeWind: the texture slides across by t * 0.03.
    const float du = std::fmod(ageTicks * 0.03f, 1.0f);
    for (size_t i = first; i < out.size(); ++i) {
        for (MeshVertex& v : out[i].v) v.u += du;
        out[i].cutout = false;
    }
}

void appendMobOverlayQuads(MobType type, const MobPose& pose, std::vector<Quad>& out) {
    if (type != MobType::Wither || !pose.powered || pose.deathTicks >= 0.0f) return;
    Placement pl;
    pl.position = pose.position;
    pl.bodyYaw = pose.bodyYaw;
    pl.scale = witherScale(pose.invulnerableTicks);
    pl.deathAngle = 0.0f;
    pl.yOffset = 0.0f;
    pl.texW = 64;
    pl.texH = 64;
    pl.texture = Texture::WitherArmor;
    pl.color = pose.team;
    const size_t first = out.size();
    appendWitherModel(pose, 0.5f, pl, out);
    // WitherAuraLayer's texture matrix: it scrolls, swaying across and creeping down.
    const float t = pose.ageInTicks;
    const float du = std::cos(t * 0.02f) * 3.0f, dv = t * 0.01f;
    for (size_t i = first; i < out.size(); ++i) {
        for (MeshVertex& v : out[i].v) {
            v.u += du;
            v.v += dv;
        }
        out[i].cutout = false;
    }
}

float mobHitKnockback(MobType type) {
    return 0.4f + mobStats(type).attackKnockback * 0.5f;
}

bool RavagerBrain::blocked(double stunRoll) {
    if (stunRoll < 0.5) {
        stunnedTick = kStunTicks;
        return true;
    }
    return false;
}

bool RavagerBrain::tick() {
    // RavagerEntity.aiStep (alive): roar, attack and stun counters.
    bool roared = false;
    if (roarTick > 0) {
        --roarTick;
        if (roarTick == kRoarAt) roared = true;
    }
    if (attackTick > 0) --attackTick;
    if (stunnedTick > 0) {
        --stunnedTick;
        if (stunnedTick == 0) roarTick = kRoarTicks;  // with RAVAGER_ROAR
    }
    return roared;
}

Vec3d ravagerStrongKnockback(double dx, double dz) {
    const double d = std::max(dx * dx + dz * dz, 0.001);
    return Vec3d{dx / d * 4.0, 0.2, dz / d * 4.0};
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
            applyDeath(pose.deathTicks, pose.baby ? 0.25f : 0.5f, pl);
            Biped b = bipedSetupAnim(pose);
            zombieArms(pose, b);
            if (pose.riding) {
                // BipedModel.riding: the legs out in front, a little apart.
                b.rightLeg.xRot = b.leftLeg.xRot = -1.4137167f;
                b.rightLeg.yRot = kPi / 10.0f;
                b.leftLeg.yRot = -kPi / 10.0f;
                b.rightLeg.zRot = 0.07853982f;
                b.leftLeg.zRot = -0.07853982f;
            }
            appendBiped(b, pl, out, false, pose.baby);
            break;
        }
        case MobType::Chicken: {
            pl.texture = Texture::Chicken;
            pl.texW = 64;
            pl.texH = 32;
            applyDeath(pose.deathTicks, 0.2f, pl);
            appendChicken(pose, pl, out);
            break;
        }
        case MobType::Skeleton:
        case MobType::WitherSkeleton: {
            const bool wither = type == MobType::WitherSkeleton;
            pl.texture = wither ? Texture::WitherSkeleton : Texture::Skeleton;
            pl.texW = 64;
            pl.texH = 32;
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendSkeleton(pose, !wither, pl, out);
            break;
        }
        case MobType::Creeper: {
            pl.texture = Texture::Creeper;
            pl.texW = 64;
            pl.texH = 32;
            creeperSwellScale(pose.swelling, pl.stretchXZ, pl.stretchY);
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendCreeper(pose, pl, out);
            break;
        }
        case MobType::Vindicator: {
            pl.texture = Texture::Vindicator;
            pl.texW = 64;
            pl.texH = 64;
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendVindicator(pose, pl, out);
            break;
        }
        case MobType::Enderman: {
            pl.texture = Texture::Enderman;
            pl.texW = 64;
            pl.texH = 32;
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendEnderman(pose, pl, out);
            break;
        }
        case MobType::MagmaCube: {
            pl.texture = Texture::MagmaCube;
            pl.texW = 64;
            pl.texH = 64;
            pl.scale = static_cast<float>(pose.cubeSize);
            applyDeath(pose.deathTicks, magmaCubeWidth(pose.cubeSize) * 0.5f, pl);
            appendMagmaCube(pl, out);
            break;
        }
        case MobType::PiglinBrute: {
            pl.texture = Texture::PiglinBrute;
            pl.texW = 64;
            pl.texH = 64;
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendPiglinBrute(pose, pl, out);
            break;
        }
        case MobType::Ghast: {
            pl.texture = pose.charging ? Texture::GhastShooting : Texture::Ghast;
            pl.texW = 64;
            pl.texH = 32;
            pl.modelShiftY = 0.6f;
            applyDeath(pose.deathTicks, 0.5f, pl);
            appendGhast(pose, pl, out);
            break;
        }
        case MobType::Wither: {
            // WitherRenderer: the flashing texture while it spawns (solid for the first 140 ticks).
            const int invul = static_cast<int>(pose.invulnerableTicks);
            pl.texture = invul > 0 && (invul > 80 || invul / 5 % 2 != 1) ? Texture::WitherInvulnerable : Texture::Wither;
            pl.texW = 64;
            pl.texH = 64;
            pl.scale = witherScale(pose.invulnerableTicks);
            applyDeath(pose.deathTicks, 0.4f, pl);
            appendWitherModel(pose, 0.0f, pl, out);
            break;
        }
        case MobType::Ravager: {
            pl.texture = Texture::Ravager;
            pl.texW = 128;
            pl.texH = 128;
            applyDeath(pose.deathTicks, stats.width * 0.5f, pl);
            appendRavager(pose, pl, out);
            break;
        }
        default:
            break;  // added with each mob
    }
}

}  // namespace steve
