#include "steve/entity_models.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <utility>

#include "steve/mobs.h"
#include "steve/weapons.h"
#include "steve/world.h"

namespace steve {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

struct V3 {
    float x, y, z;
};

V3 rotateAxis(V3 v, Axis axis, float degrees) {
    // Right-handed rotation about an axis, like Quaternion(axis, degrees, true).
    const float a = degrees * kDegToRad, c = std::cos(a), s = std::sin(a);
    switch (axis) {
        case Axis::X: return {v.x, v.y * c - v.z * s, v.y * s + v.z * c};
        case Axis::Y: return {v.x * c + v.z * s, v.y, -v.x * s + v.z * c};
        case Axis::Z: return {v.x * c - v.y * s, v.x * s + v.y * c, v.z};
    }
    return v;
}

// FaceDirection vertex order (CCW seen from outside) for a box.
void faceCorners(Direction d, const float a[3], const float b[3], V3 out[4]) {
    const float x0 = a[0], y0 = a[1], z0 = a[2], x1 = b[0], y1 = b[1], z1 = b[2];
    switch (d) {
        case Direction::Down: out[0] = {x0, y0, z1}; out[1] = {x0, y0, z0}; out[2] = {x1, y0, z0}; out[3] = {x1, y0, z1}; break;
        case Direction::Up: out[0] = {x0, y1, z0}; out[1] = {x0, y1, z1}; out[2] = {x1, y1, z1}; out[3] = {x1, y1, z0}; break;
        case Direction::North: out[0] = {x1, y1, z0}; out[1] = {x1, y0, z0}; out[2] = {x0, y0, z0}; out[3] = {x0, y1, z0}; break;
        case Direction::South: out[0] = {x0, y1, z1}; out[1] = {x0, y0, z1}; out[2] = {x1, y0, z1}; out[3] = {x1, y1, z1}; break;
        case Direction::West: out[0] = {x0, y1, z0}; out[1] = {x0, y0, z0}; out[2] = {x0, y0, z1}; out[3] = {x0, y1, z1}; break;
        case Direction::East: out[0] = {x1, y1, z1}; out[1] = {x1, y0, z1}; out[2] = {x1, y0, z0}; out[3] = {x1, y1, z0}; break;
    }
}

Direction nearestFace(const V3 corners[4]) {
    const V3 e1{corners[1].x - corners[0].x, corners[1].y - corners[0].y, corners[1].z - corners[0].z};
    const V3 e2{corners[2].x - corners[0].x, corners[2].y - corners[0].y, corners[2].z - corners[0].z};
    return getNearest(e1.y * e2.z - e1.z * e2.y, e1.z * e2.x - e1.x * e2.z, e1.x * e2.y - e1.y * e2.x);
}

}  // namespace

void bakeElements(const std::vector<ModelElement>& elements, const BlockPos& pos, int yRotation, bool shade,
                  std::vector<Quad>& out) {
    for (const ModelElement& e : elements) {
        float scale[3] = {1, 1, 1};
        if (e.rotated && e.rescale) {
            // FaceBakery: RESCALE_22_5 / RESCALE_45 on the two other axes.
            const float f = 1.0f / std::cos((std::fabs(e.angle) == 22.5f ? kPi / 8 : kPi / 4)) - 1.0f;
            for (int i = 0; i < 3; ++i) scale[i] = (static_cast<int>(e.axis) == i) ? 1.0f : 1.0f + f;
        }
        for (const ModelFace& face : e.faces) {
            V3 c[4];
            faceCorners(face.dir, e.from, e.to, c);
            Quad q;
            for (int i = 0; i < 4; ++i) {
                V3 v = c[i];
                if (e.rotated) {
                    V3 r = rotateAxis({v.x - e.origin[0], v.y - e.origin[1], v.z - e.origin[2]}, e.axis, e.angle);
                    v = {r.x * scale[0] + e.origin[0], r.y * scale[1] + e.origin[1], r.z * scale[2] + e.origin[2]};
                }
                // Blockstate "y" rotation (clockwise seen from above) about the block centre.
                for (int r = 0; r < (yRotation / 90) % 4; ++r) {
                    const float dx = v.x - 8, dz = v.z - 8;
                    v.x = 8 - dz;
                    v.z = 8 + dx;
                }
                c[i] = v;
                // BlockFaceUV.getU/getV with the face's rotation.
                const int shifted = (i + face.rotation / 90) % 4;
                const float u = (shifted == 0 || shifted == 1) ? face.uv[0] : face.uv[2];
                const float vv = (shifted == 0 || shifted == 3) ? face.uv[1] : face.uv[3];
                q.v[i] = MeshVertex{pos.x + v.x / 16.0f, pos.y + v.y / 16.0f, pos.z + v.z / 16.0f, u / 16.0f, vv / 16.0f};
            }
            q.texture = face.texture;
            q.color = DyeColor::White;
            q.face = nearestFace(c);
            q.shade = shade ? faceShade(q.face) : 1.0f;
            q.cutout = true;
            q.doubleSided = false;
            q.block = pos;
            out.push_back(q);
        }
    }
}

// ------------------------------------------------------------------ fire ---

namespace {

std::vector<ModelElement> fireFloor(Texture t) {
    // block/fire_floor.json
    ModelElement a{{0, 0, 8.8f}, {16, 22.4f, 8.8f}, true, {8, 8, 8}, Axis::X, -22.5f, true, {{Direction::South, {0, 0, 16, 16}, 0, t}}};
    ModelElement b{{0, 0, 7.2f}, {16, 22.4f, 7.2f}, true, {8, 8, 8}, Axis::X, 22.5f, true, {{Direction::North, {0, 0, 16, 16}, 0, t}}};
    ModelElement c{{8.8f, 0, 0}, {8.8f, 22.4f, 16}, true, {8, 8, 8}, Axis::Z, -22.5f, true, {{Direction::West, {0, 0, 16, 16}, 0, t}}};
    ModelElement d{{7.2f, 0, 0}, {7.2f, 22.4f, 16}, true, {8, 8, 8}, Axis::Z, 22.5f, true, {{Direction::East, {0, 0, 16, 16}, 0, t}}};
    return {a, b, c, d};
}

std::vector<ModelElement> fireSide(Texture t, bool alt) {
    // block/fire_side.json / fire_side_alt.json (alt mirrors U)
    const float u0 = alt ? 16.f : 0.f, u1 = alt ? 0.f : 16.f;
    ModelElement e{{0, 0, 0.01f}, {16, 22.4f, 0.01f}, false, {8, 8, 8}, Axis::Y, 0, false,
                   {{Direction::South, {u0, 0, u1, 16}, 0, t}, {Direction::North, {u0, 0, u1, 16}, 0, t}}};
    return {e};
}

std::vector<ModelElement> fireUp(Texture t, bool alt) {
    if (!alt) {
        // block/fire_up.json: two planes tilted about Z
        ModelElement a{{0, 16, 0}, {16, 16, 16}, true, {16, 16, 8}, Axis::Z, 22.5f, true,
                       {{Direction::Down, {0, 0, 16, 16}, 270, t}}};
        ModelElement b{{0, 16, 0}, {16, 16, 16}, true, {0, 16, 8}, Axis::Z, -22.5f, true,
                       {{Direction::Down, {0, 0, 16, 16}, 90, t}}};
        return {a, b};
    }
    // block/fire_up_alt.json: two planes tilted about X
    ModelElement a{{0, 16, 0}, {16, 16, 16}, true, {8, 16, 16}, Axis::X, -22.5f, true,
                   {{Direction::Down, {0, 0, 16, 16}, 180, t}}};
    ModelElement b{{0, 16, 0}, {16, 16, 16}, true, {8, 16, 0}, Axis::X, 22.5f, true,
                   {{Direction::Down, {0, 0, 16, 16}, 0, t}}};
    return {a, b};
}

}  // namespace

void appendFireQuads(const BlockGrid& grid, const BlockPos& pos, bool solidFloorBelow, std::vector<Quad>& out, int attach) {
    // FireBlock.getStateForPlacement: the connection properties are only set
    // when the fire is NOT standing on something sturdy or flammable.
    bool north = false, east = false, south = false, west = false, up = false;
    const bool onFloor = solidFloorBelow || grid.getBlockState(pos.below()).isFlammable() ||
                         attach == static_cast<int>(Direction::Down);
    if (!onFloor) {
        north = grid.getBlockState(pos.relative(Direction::North)).isFlammable();
        east = grid.getBlockState(pos.relative(Direction::East)).isFlammable();
        south = grid.getBlockState(pos.relative(Direction::South)).isFlammable();
        west = grid.getBlockState(pos.relative(Direction::West)).isFlammable();
        up = grid.getBlockState(pos.above()).isFlammable();
    }
    // Fire lit on a surface hugs it, whatever the surface is made of.
    if (attach >= 0) {
        switch (static_cast<Direction>(attach)) {
            case Direction::North: north = true; break;
            case Direction::East: east = true; break;
            case Direction::South: south = true; break;
            case Direction::West: west = true; break;
            case Direction::Up: up = true; break;
            case Direction::Down: break;
        }
    }
    const bool noConnections = !north && !east && !south && !west && !up;
    if (noConnections) {
        bakeElements(fireFloor(Texture::Fire0), pos, 0, false, out);
        bakeElements(fireFloor(Texture::Fire1), pos, 0, false, out);
    }
    const bool sides[4] = {north || noConnections, east || noConnections, south || noConnections, west || noConnections};
    for (int i = 0; i < 4; ++i) {
        if (!sides[i]) continue;
        for (Texture t : {Texture::Fire0, Texture::Fire1})
            for (bool alt : {false, true}) bakeElements(fireSide(t, alt), pos, i * 90, false, out);
    }
    if (up) {
        for (Texture t : {Texture::Fire0, Texture::Fire1})
            for (bool alt : {false, true}) bakeElements(fireUp(t, alt), pos, 0, false, out);
    }
}

// ------------------------------------------------------------ primed TNT ---

PrimedTntLook primedTntLook(int fuse, float partialTick) {
    PrimedTntLook look{1.0f, 0.0f};
    const float life = static_cast<float>(fuse) - partialTick + 1.0f;
    if (life < 10.0f) {
        float f = 1.0f - life / 10.0f;
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        f *= f;
        f *= f;
        look.scale = 1.0f + f * 0.3f;
    }
    if (fuse / 5 % 2 == 0) look.flashAlpha = (1.0f - life / 100.0f) * 0.8f;
    return look;
}

void appendPrimedTntQuads(const Vec3d& pos, float scale, std::vector<Quad>& out, bool blue) {
    std::vector<Quad> cube;
    appendBlockQuads(nullptr, {0, 0, 0}, blue ? BlockState::tntBlue() : BlockState::tnt(), cube);
    for (Quad& q : cube) {
        for (MeshVertex& v : q.v) {
            v.x = static_cast<float>(pos.x) + (v.x - 0.5f) * scale;
            v.y = static_cast<float>(pos.y) + 0.5f + (v.y - 0.5f) * scale;
            v.z = static_cast<float>(pos.z) + (v.z - 0.5f) * scale;
        }
        q.block = BlockPos::containing(pos);
        out.push_back(q);
    }
}

// -------------------------------------------------------------- minecart ---

MinecartPose minecartPose(const BlockGrid& grid, const Vec3d& pos, float yaw, float pitch) {
    MinecartPose pose{pos, yaw, pitch};
    const Optional<Vec3d> on = Minecart::getPos(grid, pos.x, pos.y, pos.z);
    if (!on) return pose;
    Optional<Vec3d> ahead = Minecart::getPosOffs(grid, pos.x, pos.y, pos.z, 0.3f);
    Optional<Vec3d> behind = Minecart::getPosOffs(grid, pos.x, pos.y, pos.z, -0.3f);
    if (!ahead) ahead = on;
    if (!behind) behind = on;
    pose.position = {on->x, (ahead->y + behind->y) / 2.0, on->z};
    Vec3d d = *behind - *ahead;
    const double len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    if (len != 0.0) {
        d = d * (1.0 / len);
        pose.yaw = static_cast<float>(std::atan2(d.z, d.x) * 180.0 / kPi);
        pose.pitch = static_cast<float>(std::atan(d.y) * 73.0);
    }
    return pose;
}

namespace {

struct Cube {
    int texU, texV;
    float x0, y0, z0;
    int w, h, d;
    float px, py, pz;  // setPos
    float xRot, yRot, zRot;  // radians
};

// MinecartModel constructor; cubes[5].y = 4 - (-0.1) from MinecartModel.render.
const Cube kMinecartCubes[6] = {
    {0, 10, -10, -8, -1, 20, 16, 2, 0, 4, 0, kPi / 2, 0, 0},
    {0, 0, -8, -9, -1, 16, 8, 2, -9, 4, 0, 0, kPi * 3 / 2, 0},
    {0, 0, -8, -9, -1, 16, 8, 2, 9, 4, 0, 0, kPi / 2, 0},
    {0, 0, -8, -9, -1, 16, 8, 2, 0, 4, -7, 0, kPi, 0},
    {0, 0, -8, -9, -1, 16, 8, 2, 0, 4, 7, 0, 0, 0},
    {44, 10, -9, -7, -1, 18, 14, 1, 0, 4.1f, 0, -kPi / 2, 0, 0},
};

}  // namespace

void appendMinecartQuads(const MinecartPose& pose, std::vector<Quad>& out) {
    constexpr float kTexW = 64, kTexH = 32, kScale = 0.0625f;
    for (const Cube& c : kMinecartCubes) {
        // ModelBox vertices and its six TexturedQuads.
        const float x0 = c.x0, y0 = c.y0, z0 = c.z0;
        const float x1 = x0 + c.w, y1 = y0 + c.h, z1 = z0 + c.d;
        const V3 p[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                         {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
        const int u = c.texU, v = c.texV, w = c.w, h = c.h, d = c.d;
        struct Poly { int idx[4]; int u0, v0, u1, v1; };
        const Poly polys[6] = {
            {{5, 1, 2, 6}, u + d + w, v + d, u + d + w + d, v + d + h},
            {{0, 4, 7, 3}, u, v + d, u + d, v + d + h},
            {{5, 4, 0, 1}, u + d, v, u + d + w, v + d},
            {{2, 3, 7, 6}, u + d + w, v + d, u + d + w + w, v},
            {{1, 0, 3, 2}, u + d, v + d, u + d + w, v + d + h},
            {{4, 5, 6, 7}, u + d + w + d, v + d, u + d + w + d + w, v + d + h},
        };
        for (const Poly& poly : polys) {
            // TexturedQuad: v0 -> (u1, v0), v1 -> (u0, v0), v2 -> (u0, v1), v3 -> (u1, v1).
            const float us[4] = {poly.u1 / kTexW, poly.u0 / kTexW, poly.u0 / kTexW, poly.u1 / kTexW};
            const float vs[4] = {poly.v0 / kTexH, poly.v0 / kTexH, poly.v1 / kTexH, poly.v1 / kTexH};
            Quad q;
            V3 world[4];
            for (int i = 0; i < 4; ++i) {
                // RendererModel.render: translate(pos * s), rotate Z, Y, X; box * s.
                V3 m{p[poly.idx[i]].x * kScale, p[poly.idx[i]].y * kScale, p[poly.idx[i]].z * kScale};
                m = rotateAxis(m, Axis::X, c.xRot / kDegToRad);
                m = rotateAxis(m, Axis::Y, c.yRot / kDegToRad);
                m = rotateAxis(m, Axis::Z, c.zRot / kDegToRad);
                m = {m.x + c.px * kScale, m.y + c.py * kScale, m.z + c.pz * kScale};
                // MinecartRenderer: translate(pos + 0.375 up), rotate Y(180 - yaw), Z(-pitch), scale(-1, -1, 1).
                m = {-m.x, -m.y, m.z};
                m = rotateAxis(m, Axis::Z, -pose.pitch);
                m = rotateAxis(m, Axis::Y, 180.0f - pose.yaw);
                world[i] = {static_cast<float>(pose.position.x) + m.x, static_cast<float>(pose.position.y) + 0.375f + m.y,
                            static_cast<float>(pose.position.z) + m.z};
                q.v[i] = MeshVertex{world[i].x, world[i].y, world[i].z, us[i], vs[i]};
            }
            q.texture = Texture::Minecart;
            q.color = DyeColor::White;
            q.face = nearestFace(world);
            q.shade = faceShade(q.face);
            q.cutout = true;
            q.doubleSided = true;  // the scale(-1,-1,1) flips winding; draw both sides
            q.block = BlockPos::containing(pose.position);
            out.push_back(q);
        }
    }
}

// ---------------------------------------------------------------- player ---

namespace {

struct PlayerPart {
    int texU, texV;
    float x0, y0, z0;
    int w, h, d;
    float px, py, pz;  // rotation point
};

// PlayerModel (64x64 skin, 4px arms). Order: head, body, right arm, left arm, right leg, left leg.
const PlayerPart kPlayerParts[6] = {
    {0, 0, -4, -8, -4, 8, 8, 8, 0, 0, 0},
    {16, 16, -4, 0, -2, 8, 12, 4, 0, 0, 0},
    {40, 16, -3, -2, -2, 4, 12, 4, -5, 2, 0},
    {32, 48, -1, -2, -2, 4, 12, 4, 5, 2, 0},
    {0, 16, -2, 0, -2, 4, 12, 4, -1.9f, 12, 0},
    {16, 48, -2, 0, -2, 4, 12, 4, 1.9f, 12, 0},
};
// The slim model's (Alex) arms: 3px wide, pivots half a pixel lower. Right arm, left arm.
const PlayerPart kSlimArms[2] = {
    {40, 16, -2, -2, -2, 3, 12, 4, -5, 2.5f, 0},
    {32, 48, -1, -2, -2, 3, 12, 4, 5, 2.5f, 0},
};

// The skin's second layer (PlayerModel.hat from BipedModel, jacket, sleeves, pants): the same poses as
// parts 0, 1, 2, 3, 4, 5, boxes inflated by 0.5 (hat) or 0.25 (the rest). Slim sleeves are 3px wide.
struct WearPart {
    int pose;
    PlayerPart box;
    float inflate;
};
const WearPart kWearParts[6] = {
    {0, {32, 0, -4, -8, -4, 8, 8, 8, 0, 0, 0}, 0.5f},
    {1, {16, 32, -4, 0, -2, 8, 12, 4, 0, 0, 0}, 0.25f},
    {2, {40, 32, -3, -2, -2, 4, 12, 4, -5, 2, 0}, 0.25f},
    {3, {48, 48, -1, -2, -2, 4, 12, 4, 5, 2, 0}, 0.25f},
    {4, {0, 32, -2, 0, -2, 4, 12, 4, -1.9f, 12, 0}, 0.25f},
    {5, {0, 48, -2, 0, -2, 4, 12, 4, 1.9f, 12, 0}, 0.25f},
};
const PlayerPart kSlimSleeves[2] = {
    {40, 32, -2, -2, -2, 3, 12, 4, -5, 2.5f, 0},
    {48, 48, -1, -2, -2, 3, 12, 4, 5, 2.5f, 0},
};

// BipedModel (64x32 armour texture): head, body, right arm, left arm, right leg, left leg. The left arm and
// leg reuse the right ones' texture mirrored. BipedArmorLayer draws the 1.0 model with layer 1 (helmet,
// chestplate, boots: every part) and the 0.5 model with layer 2 (leggings: body and legs).
const PlayerPart kArmorParts[6] = {
    {0, 0, -4, -8, -4, 8, 8, 8, 0, 0, 0},
    {16, 16, -4, 0, -2, 8, 12, 4, 0, 0, 0},
    {40, 16, -3, -2, -2, 4, 12, 4, -5, 2, 0},
    {40, 16, -1, -2, -2, 4, 12, 4, 5, 2, 0},
    {0, 16, -2, 0, -2, 4, 12, 4, -1.9f, 12, 0},
    {0, 16, -2, 0, -2, 4, 12, 4, 1.9f, 12, 0},
};

}  // namespace

void appendPlayerQuads(const PlayerPose& pose, std::vector<Quad>& out) {
    constexpr float kScale = 0.0625f;
    // BipedModel.setRotationAngles.
    // LivingRenderer.render: a passenger's limbs don't swing.
    const float swing = pose.riding ? 0.0f : pose.limbSwing * 0.6662f, amount = pose.riding ? 0.0f : pose.limbSwingAmount;
    float xRot[6] = {pose.headPitch * kDegToRad, 0.0f,
                     std::cos(swing + static_cast<float>(kPi)) * 2.0f * amount * 0.5f,
                     std::cos(swing) * 2.0f * amount * 0.5f,
                     std::cos(swing) * 1.4f * amount,
                     std::cos(swing + static_cast<float>(kPi)) * 1.4f * amount};
    float yRot[6] = {pose.headYaw * kDegToRad, 0, 0, 0, 0, 0};
    float zRot[6] = {0, 0, 0, 0, 0, 0};
    // BipedModel.setRotationAngles, isSitting (before the arm poses): arms a little forward, legs out in front.
    if (pose.riding) {
        xRot[2] += -0.62831855f;
        xRot[3] += -0.62831855f;
        xRot[4] = xRot[5] = -1.4137167f;
        yRot[4] = 0.31415927f;
        yRot[5] = -0.31415927f;
        zRot[4] = 0.07853982f;
        zRot[5] = -0.07853982f;
    }
    // BipedModel.setRotationAngles, rightArmPose ITEM: the arm hangs bent a little forward.
    if (pose.holdsItem) xRot[2] = xRot[2] * 0.5f - 0.31415927f;
    // BipedModel.setRotationAngles' swingProgress block (as bipedSetupAnim in steve_mobs.cpp): the body
    // twists, the arms' rotation points swing round with it and the right arm chops down.
    float pivotDX[6] = {0, 0, 0, 0, 0, 0}, pivotDZ[6] = {0, 0, 0, 0, 0, 0};
    const float attackTime = pose.swingProgress;
    if (attackTime > 0.0f) {
        yRot[1] = std::sin(std::sqrt(attackTime) * static_cast<float>(kPi) * 2.0f) * 0.2f;
        pivotDZ[2] = std::sin(yRot[1]) * 5.0f;
        pivotDX[2] = 5.0f - std::cos(yRot[1]) * 5.0f;
        pivotDZ[3] = -std::sin(yRot[1]) * 5.0f;
        pivotDX[3] = std::cos(yRot[1]) * 5.0f - 5.0f;
        yRot[2] += yRot[1];
        yRot[3] += yRot[1];
        xRot[3] += yRot[1];
        float f = 1.0f - attackTime;
        f *= f;
        f *= f;
        f = 1.0f - f;
        const float f1 = std::sin(f * static_cast<float>(kPi));
        const float f2 = std::sin(attackTime * static_cast<float>(kPi)) * -(xRot[0] - 0.7f) * 0.75f;
        xRot[2] -= f1 * 1.2f + f2;
        yRot[2] += yRot[1] * 2.0f;
        zRot[2] += std::sin(attackTime * static_cast<float>(kPi)) * -0.4f;
    }
    // Idle sway (BipedModel.func_212844_a / PlayerModel).
    const float sway = std::cos(pose.ageInTicks * 0.09f) * 0.05f + 0.05f;
    const float bob = std::sin(pose.ageInTicks * 0.067f) * 0.05f;
    zRot[2] += sway;
    zRot[3] -= sway;
    xRot[2] += bob;
    xRot[3] -= bob;

    // Rotation points (head, body, right arm, left arm, right leg, left leg). The armour is a BipedModel, so
    // its arms stay at the classic height even when the skin's slim arms sit half a pixel lower.
    // BipedModel.setRotationAngles, swimAnimation == 1: head tipped up from the flat body, arms crawl
    // (the right one keeps its swing while attacking), legs flutter. shortcut: no swimAnimation blend-in.
    if (pose.swimming) {
        auto quad = [](float a) { return -65.0f * a + a * a; };
        const float pi = static_cast<float>(kPi), f1 = std::fmod(pose.limbSwing, 26.0f);
        xRot[0] = -pi / 4.0f;
        for (int arm = 2; arm <= 3; ++arm) {
            if (arm == 2 && pose.swingProgress > 0.0f) continue;
            const float side = arm == 2 ? -1.0f : 1.0f;  // right arm's z swings the other way
            yRot[arm] = pi;
            if (f1 < 14.0f) {
                xRot[arm] = 0.0f;
                zRot[arm] = pi + side * 1.8707964f * quad(f1) / quad(14.0f);
            } else if (f1 < 22.0f) {
                const float t = (f1 - 14.0f) / 8.0f;
                xRot[arm] = pi / 2.0f * t;
                zRot[arm] = arm == 2 ? 1.2707963f + 1.8707964f * t : 5.012389f - 1.8707964f * t;
            } else {
                xRot[arm] = pi / 2.0f - pi / 2.0f * (f1 - 22.0f) / 4.0f;
                zRot[arm] = pi;
            }
        }
        xRot[4] = 0.3f * std::cos(pose.limbSwing * 0.33333334f);
        xRot[5] = 0.3f * std::cos(pose.limbSwing * 0.33333334f + pi);
    }

    float pivotY[6], armorPivotY[6], pivotZ[6];
    for (int part = 0; part < 6; ++part) {
        pivotY[part] = armorPivotY[part] = kPlayerParts[part].py;
        pivotZ[part] = kPlayerParts[part].pz + pivotDZ[part];
    }
    if (pose.slimArms) pivotY[2] = pivotY[3] = 2.5f;
    // PlayerEntity.getYOffset: a seated player sits 0.35 blocks below its mount's seat.
    float yOffset = pose.riding ? -0.35f : 0.0f;
    if (pose.sneaking && !pose.swimming) {
        // BipedModel.setRotationAngles with isSneak, and PlayerRenderer's -0.125 render offset.
        xRot[1] = 0.5f;
        xRot[2] += 0.4f;
        xRot[3] += 0.4f;
        pivotZ[4] = pivotZ[5] = 4.0f;
        for (float* pivots : {pivotY, armorPivotY}) {
            pivots[4] = pivots[5] = 12.2f;
            pivots[0] = 4.2f;
            pivots[1] = 3.2f;
            pivots[2] = pivots[3] = 5.2f;
        }
        yOffset = -0.125f;
    }
    // BOW_AND_ARROW, after the sneak and sway: both arms raised along the head, the left one turned in.
    if (pose.holdsItem && pose.heldItem == HeldItem::Bow && pose.drawTicks >= 0.0f) {
        yRot[2] = -0.1f + yRot[0];
        yRot[3] = 0.1f + yRot[0] + 0.4f;
        xRot[2] = xRot[3] = -static_cast<float>(kPi) / 2.0f + xRot[0];
    }
    // CROSSBOW_CHARGE, after the sneak and sway: the left arm draws the string back over the charge.
    else if (pose.holdsItem && pose.heldItem == HeldItem::Crossbow && pose.drawTicks >= 0.0f && !pose.crossbowLoaded) {
        const float charge = std::min(pose.drawTicks, static_cast<float>(kCrossbowChargeTicks)) / kCrossbowChargeTicks;
        yRot[2] = -0.8f;
        xRot[2] = -0.97079635f;
        yRot[3] = 0.4f + (0.85f - 0.4f) * charge;
        xRot[3] = -0.97079635f + (-static_cast<float>(kPi) / 2.0f + 0.97079635f) * charge;
    }
    // CROSSBOW_HOLD, after the sneak and sway: both arms aim along the head.
    else if (pose.holdsItem && pose.heldItem == HeldItem::Crossbow && pose.crossbowLoaded) {
        yRot[2] = -0.3f + yRot[0];
        yRot[3] = 0.6f + yRot[0];
        xRot[2] = -static_cast<float>(kPi) / 2.0f + xRot[0] + 0.1f;
        xRot[3] = -1.5f + xRot[0];
    }

    // LivingRenderer.applyRotations: the death fall. It pivots about the feet, so the arm that ends up
    // underneath is lifted onto the floor (half the body's width, which is 0.5 blocks with the arms).
    float deathAngle = 0.0f;
    if (pose.deathTicks >= 0.0f) {
        float f = (pose.deathTicks - 1.0f) / 20.0f * 1.6f;
        f = f < 0.0f ? 0.0f : std::sqrt(f);
        if (f > 1.0f) f = 1.0f;
        deathAngle = f * 90.0f;
        yOffset += 0.5f * 0.9375f * std::sin(deathAngle * kDegToRad);
    }

    // LivingRenderer: rotate Y(180 - yaw), rotate Z(death), scale(-1, -1, 1) and translate(0, -1.501, 0);
    // PlayerRenderer.preRenderCallback: scale 0.9375. From model space (blocks) to grid space.
    auto place = [&](V3 m) {
        m = {-m.x, 1.501f - m.y, m.z};
        m = {m.x * 0.9375f, m.y * 0.9375f, m.z * 0.9375f};
        if (deathAngle != 0.0f) m = rotateAxis(m, Axis::Z, deathAngle);
        // PlayerRenderer.applyRotations, swimming: lie along the pitch, sunk a block and 0.3 back.
        if (pose.swimming) m = rotateAxis({m.x, m.y - 1.0f, m.z + 0.3f}, Axis::X, -90.0f - pose.headPitch);
        m = rotateAxis(m, Axis::Y, 180.0f - pose.bodyYaw);
        m.y += yOffset;
        return V3{static_cast<float>(pose.position.x) + m.x, static_cast<float>(pose.position.y) + m.y,
                  static_cast<float>(pose.position.z) + m.z};
    };

    // ModelBox + RendererModel.render for one cuboid posed like `part`. `inflate` grows the box (the texture
    // coordinates keep the original size); `mirror` is ModelBox's mirror flag for the left arm and leg.
    auto emitBox = [&](const PlayerPart& c, int part, const float* pivots, float inflate, bool mirror, Texture texture,
                       DyeColor color, float texW, float texH) {
        float x0 = c.x0 - inflate, y0 = c.y0 - inflate, z0 = c.z0 - inflate;
        float x1 = c.x0 + c.w + inflate, y1 = c.y0 + c.h + inflate, z1 = c.z0 + c.d + inflate;
        if (mirror) std::swap(x0, x1);
        const V3 p[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                         {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
        const int u = c.texU, v = c.texV, w = c.w, h = c.h, d = c.d;
        struct Poly { int idx[4]; int u0, v0, u1, v1; };
        const Poly polys[6] = {
            {{5, 1, 2, 6}, u + d + w, v + d, u + d + w + d, v + d + h},
            {{0, 4, 7, 3}, u, v + d, u + d, v + d + h},
            {{5, 4, 0, 1}, u + d, v, u + d + w, v + d},
            {{2, 3, 7, 6}, u + d + w, v + d, u + d + w + w, v},
            {{1, 0, 3, 2}, u + d, v + d, u + d + w, v + d + h},
            {{4, 5, 6, 7}, u + d + w + d, v + d, u + d + w + d + w, v + d + h},
        };
        for (const Poly& poly : polys) {
            const float us[4] = {poly.u1 / texW, poly.u0 / texW, poly.u0 / texW, poly.u1 / texW};
            const float vs[4] = {poly.v0 / texH, poly.v0 / texH, poly.v1 / texH, poly.v1 / texH};
            Quad q;
            V3 world[4];
            for (int i = 0; i < 4; ++i) {
                // RendererModel.render: translate(point * s), rotate Z, Y, X; box * s.
                V3 m{p[poly.idx[i]].x * kScale, p[poly.idx[i]].y * kScale, p[poly.idx[i]].z * kScale};
                m = rotateAxis(m, Axis::X, xRot[part] / kDegToRad);
                m = rotateAxis(m, Axis::Y, yRot[part] / kDegToRad);
                m = rotateAxis(m, Axis::Z, zRot[part] / kDegToRad);
                m = {m.x + (c.px + pivotDX[part]) * kScale, m.y + pivots[part] * kScale, m.z + pivotZ[part] * kScale};
                world[i] = place(m);
                // A mirrored box flips each face (TexturedQuad.flipFace reverses the vertex order).
                q.v[mirror ? 3 - i : i] = MeshVertex{world[i].x, world[i].y, world[i].z, us[i], vs[i]};
            }
            q.texture = texture;
            q.color = color;
            q.face = nearestFace(world);
            q.shade = faceShade(q.face);
            q.cutout = true;
            q.doubleSided = true;  // the scale(-1,-1,1) flips winding; draw both sides
            q.block = BlockPos::containing(pose.position);
            out.push_back(q);
        }
    };

    for (int part = 0; part < 6; ++part) {
        const bool slimArm = pose.slimArms && (part == 2 || part == 3);
        emitBox(slimArm ? kSlimArms[part - 2] : kPlayerParts[part], part, pivotY, 0.0f, false, Texture::Steve,
                DyeColor::White, 64, 64);
    }
    if (pose.skinOverlay) {
        for (const WearPart& wear : kWearParts) {
            const bool slimArm = pose.slimArms && (wear.pose == 2 || wear.pose == 3);
            emitBox(slimArm ? kSlimSleeves[wear.pose - 2] : wear.box, wear.pose, pivotY, wear.inflate, false,
                    Texture::Steve, DyeColor::White, 64, 64);
        }
    }
    if (pose.leatherArmor) {
        // Dyed leather: the base layer in the team's dye colour, then the overlay (the undyed parts) untinted.
        for (int part = 0; part < 6; ++part) {  // layer 1 at 1.0: helmet, chestplate, boots
            const bool left = part == 3 || part == 5;
            emitBox(kArmorParts[part], part, armorPivotY, 1.0f, left, Texture::ArmorLeather1, pose.teamColor, 64, 32);
            emitBox(kArmorParts[part], part, armorPivotY, 1.0f, left, Texture::ArmorLeather1Overlay, DyeColor::White, 64, 32);
        }
        for (int part : {1, 4, 5}) {  // layer 2 at 0.5: leggings
            const bool left = part == 5;
            emitBox(kArmorParts[part], part, armorPivotY, 0.5f, left, Texture::ArmorLeather2, pose.teamColor, 64, 32);
            emitBox(kArmorParts[part], part, armorPivotY, 0.5f, left, Texture::ArmorLeather2Overlay, DyeColor::White, 64, 32);
        }
    }

    if (pose.holdsItem) {
        // HeldItemLayer: into the right hand (translateToHand = the arm's pivot and rotation; sneaking also
        // lowers the item by 0.2).
        std::vector<Quad> item;
        appendThirdPersonItemQuads(pose.heldItem, pose.teamColor, item,
                                   pose.drawTicks, pose.crossbowLoaded);
        for (Quad q : item) {
            V3 world[4];
            for (int i = 0; i < 4; ++i) {
                V3 m{q.v[i].x, q.v[i].y, q.v[i].z};
                m = rotateAxis(m, Axis::X, xRot[2] / kDegToRad);
                m = rotateAxis(m, Axis::Y, yRot[2] / kDegToRad);
                m = rotateAxis(m, Axis::Z, zRot[2] / kDegToRad);
                // PlayerModel.translateToHand: the slim right arm moves the hand half a pixel in.
                m = {m.x + (kPlayerParts[2].px + pivotDX[2] + (pose.slimArms ? 0.5f : 0.0f)) * kScale, m.y + pivotY[2] * kScale,
                     m.z + pivotZ[2] * kScale};
                if (pose.sneaking) m.y += 0.2f;
                world[i] = place(m);
                q.v[i].x = world[i].x;
                q.v[i].y = world[i].y;
                q.v[i].z = world[i].z;
            }
            q.face = nearestFace(world);
            q.shade = faceShade(q.face);
            q.cutout = true;
            q.doubleSided = true;  // the scale(-1,-1,1) flips winding
            q.block = BlockPos::containing(pose.position);
            out.push_back(q);
        }
    }
}

// ----------------------------------------------------------------- arrow ---

void appendArrowQuads(const Vec3d& pos, float yawDeg, float pitchDeg, std::vector<Quad>& out) {
    // ArrowRenderer.render: rotate Y(yaw - 90), rotate Z(pitch), rotate X(45), scale 0.05625,
    // translate(-4, 0, 0); a two-sided end cap, then four body quads rotated 90 degrees apart about X.
    constexpr float kScale = 0.05625f;
    struct Vert { float x, y, z, u, v; };
    auto emit = [&](const Vert (&vs)[4], int xTurns) {
        Quad q;
        V3 world[4];
        for (int i = 0; i < 4; ++i) {
            V3 m{vs[i].x, vs[i].y, vs[i].z};
            m = rotateAxis(m, Axis::X, 90.0f * static_cast<float>(xTurns));
            m = {(m.x - 4.0f) * kScale, m.y * kScale, m.z * kScale};
            m = rotateAxis(m, Axis::X, 45.0f);
            m = rotateAxis(m, Axis::Z, pitchDeg);
            m = rotateAxis(m, Axis::Y, yawDeg - 90.0f);
            world[i] = {static_cast<float>(pos.x) + m.x, static_cast<float>(pos.y) + m.y, static_cast<float>(pos.z) + m.z};
            q.v[i] = MeshVertex{world[i].x, world[i].y, world[i].z, vs[i].u, vs[i].v};
        }
        q.texture = Texture::Arrow;
        q.color = DyeColor::White;
        q.face = nearestFace(world);
        q.shade = faceShade(q.face);
        q.cutout = true;
        q.doubleSided = true;
        q.block = BlockPos::containing(pos);
        out.push_back(q);
    };
    // The nock end: the quad is drawn once facing each way.
    const Vert capA[4] = {{-7, -2, -2, 0.0f, 0.15625f}, {-7, -2, 2, 0.15625f, 0.15625f},
                          {-7, 2, 2, 0.15625f, 0.3125f}, {-7, 2, -2, 0.0f, 0.3125f}};
    const Vert capB[4] = {{-7, 2, -2, 0.0f, 0.15625f}, {-7, 2, 2, 0.15625f, 0.15625f},
                          {-7, -2, 2, 0.15625f, 0.3125f}, {-7, -2, -2, 0.0f, 0.3125f}};
    emit(capA, 0);
    emit(capB, 0);
    const Vert body[4] = {{-8, -2, 0, 0.0f, 0.0f}, {8, -2, 0, 0.5f, 0.0f}, {8, 2, 0, 0.5f, 0.15625f}, {-8, 2, 0, 0.0f, 0.15625f}};
    for (int j = 0; j < 4; ++j) emit(body, j + 1);
}

// ---------------------------------------------------------- thrown items ---

void appendBillboardQuads(const Vec3d& pos, float size, Texture texture, const Vec3d& right, const Vec3d& up,
                          std::vector<Quad>& out) {
    // SpriteRenderer: the item sprite on a quad facing the camera, centred on the entity.
    const double h = size * 0.5;
    const Vec3d r = right * h, u = up * h;
    const Vec3d c[4] = {pos - r - u, pos + r - u, pos + r + u, pos - r + u};
    const float us[4] = {0, 1, 1, 0}, vs[4] = {1, 1, 0, 0};
    Quad q;
    V3 world[4];
    for (int i = 0; i < 4; ++i) {
        world[i] = {static_cast<float>(c[i].x), static_cast<float>(c[i].y), static_cast<float>(c[i].z)};
        q.v[i] = MeshVertex{world[i].x, world[i].y, world[i].z, us[i], vs[i]};
    }
    q.texture = texture;
    q.color = DyeColor::White;
    q.face = nearestFace(world);
    q.shade = 1.0f;  // full bright, like the entity's item sprite under its own light
    q.cutout = true;
    q.doubleSided = true;
    q.block = BlockPos::containing(pos);
    out.push_back(q);
}

// ------------------------------------------------------------- first person ---

void appendFirstPersonArmQuads(float swingProgress, float equipProgress, std::vector<Quad>& out, bool slim) {
    constexpr float kTexW = 64, kTexH = 64, kScale = 0.0625f;
    // renderArmFirstPerson (right hand, f = 1).
    const float f1 = std::sqrt(swingProgress);
    const float f2 = -0.3f * std::sin(f1 * kPi);
    const float f3 = 0.4f * std::sin(f1 * kPi * 2.0f);
    const float f4 = -0.4f * std::sin(swingProgress * kPi);
    const float f5 = std::sin(swingProgress * swingProgress * kPi);
    const float f6 = std::sin(f1 * kPi);
    // The right arm: PlayerModel's box, rotated by nothing (renderRightArm zeroes it) about its pivot.
    const float x0 = slim ? -2.0f : -3.0f, y0 = -2, z0 = -2, x1 = 1, y1 = 10, z1 = 2;
    const int u = 40, v = 16, w = slim ? 3 : 4, h = 12, d = 4;
    const V3 p[8] = {{x0, y0, z0}, {x1, y0, z0}, {x1, y1, z0}, {x0, y1, z0},
                     {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}};
    struct Poly { int idx[4]; int u0, v0, u1, v1; };
    const Poly polys[6] = {
        {{5, 1, 2, 6}, u + d + w, v + d, u + d + w + d, v + d + h},
        {{0, 4, 7, 3}, u, v + d, u + d, v + d + h},
        {{5, 4, 0, 1}, u + d, v, u + d + w, v + d},
        {{2, 3, 7, 6}, u + d + w, v + d, u + d + w + w, v},
        {{1, 0, 3, 2}, u + d, v + d, u + d + w, v + d + h},
        {{4, 5, 6, 7}, u + d + w + d, v + d, u + d + w + d + w, v + d + h},
    };
    for (const Poly& poly : polys) {
        const float us[4] = {poly.u1 / kTexW, poly.u0 / kTexW, poly.u0 / kTexW, poly.u1 / kTexW};
        const float vs[4] = {poly.v0 / kTexH, poly.v0 / kTexH, poly.v1 / kTexH, poly.v1 / kTexH};
        Quad q;
        V3 world[4];
        for (int i = 0; i < 4; ++i) {
            V3 m{p[poly.idx[i]].x * kScale, p[poly.idx[i]].y * kScale, p[poly.idx[i]].z * kScale};
            m = {m.x - 5.0f * kScale, m.y + 2.0f * kScale, m.z};  // rotation point (-5, 2, 0)
            m = {m.x + 5.6f, m.y, m.z};
            m = rotateAxis(m, Axis::Y, -135.0f);
            m = rotateAxis(m, Axis::X, 200.0f);
            m = rotateAxis(m, Axis::Z, 120.0f);
            m = {m.x - 1.0f, m.y + 3.6f, m.z + 3.5f};
            m = rotateAxis(m, Axis::Z, f5 * -20.0f);
            m = rotateAxis(m, Axis::Y, f6 * 70.0f);
            m = rotateAxis(m, Axis::Y, 45.0f);
            m = {m.x + f2 + 0.64000005f, m.y + f3 - 0.6f + equipProgress * -0.6f, m.z + f4 - 0.71999997f};
            world[i] = m;
            q.v[i] = MeshVertex{m.x, m.y, m.z, us[i], vs[i]};
        }
        q.texture = Texture::Steve;
        q.color = DyeColor::White;
        q.face = nearestFace(world);
        q.shade = 1.0f;
        q.cutout = true;
        q.doubleSided = true;
        q.block = BlockPos{0, 0, 0};
        out.push_back(q);
    }
}

// -------------------------------------------------------------- held items ---

namespace {

struct SpriteMask { int w = 0, h = 0; std::vector<unsigned char> opaque; };
std::map<std::string, SpriteMask>& spriteMasks() {
    static std::map<std::string, SpriteMask> masks;
    return masks;
}

const char* spriteMaskName(Texture t) {
    switch (t) {
        case Texture::Rail: return "rail";
        case Texture::Ladder: return "ladder";
        case Texture::ItemSword: return "sword";
        case Texture::ItemBow: return "bow";
        case Texture::ItemBowPulling0: return "bow_pulling_0";
        case Texture::ItemBowPulling1: return "bow_pulling_1";
        case Texture::ItemBowPulling2: return "bow_pulling_2";
        case Texture::ItemCrossbow: return "crossbow";
        case Texture::ItemCrossbowPulling0: return "crossbow_pulling_0";
        case Texture::ItemCrossbowPulling1: return "crossbow_pulling_1";
        case Texture::ItemCrossbowPulling2: return "crossbow_pulling_2";
        case Texture::ItemCrossbowArrow: return "crossbow_arrow";
        case Texture::ItemFlintAndSteel: return "flint_and_steel";
        case Texture::ItemEnderPearl: return "ender_pearl";
        case Texture::ItemFireChargeRed: return "fire_charge_red";
        case Texture::ItemFireChargeBlu: return "fire_charge_blu";
        case Texture::ItemZombieSpawnEgg: return "zombie_spawn_egg";
        case Texture::ItemRavagerSpawnEgg: return "ravager_spawn_egg";
        case Texture::ItemSkeletonSpawnEgg: return "skeleton_spawn_egg";
        case Texture::ItemWitherSkeletonSpawnEgg: return "wither_skeleton_spawn_egg";
        case Texture::ItemCreeperSpawnEgg: return "creeper_spawn_egg";
        case Texture::ItemVindicatorSpawnEgg: return "vindicator_spawn_egg";
        case Texture::ItemEndermanSpawnEgg: return "enderman_spawn_egg";
        case Texture::ItemMagmaCubeSpawnEgg: return "magma_cube_spawn_egg";
        case Texture::ItemPiglinBruteSpawnEgg: return "piglin_brute_spawn_egg";
        case Texture::ItemGoldenAxe: return "golden_axe";
        case Texture::ItemStoneSword: return "stone_sword";
        case Texture::ItemIronAxe: return "iron_axe";
        case Texture::ItemDiamondAxe: return "diamond_axe";
        case Texture::ItemDiamondPickaxe: return "diamond_pickaxe";
        case Texture::ItemNetheriteHoe: return "netherite_hoe";
        case Texture::ItemMace: return "mace";
        case Texture::ItemWindCharge: return "wind_charge";
        case Texture::ItemGhastSpawnEgg: return "ghast_spawn_egg";
        case Texture::ItemWitherSummon: return "wither_summon";
        case Texture::ItemGoatHorn: return "goat_horn";
        default: return nullptr;
    }
}

// A generated item model: the 16x16 sprite as a thin slab (front and back faces) in 0..1 space,
// plus the edge quads that join the two faces.
void appendSprite(Texture texture, std::vector<Quad>& out) {
    const float zf = 8.5f / 16.0f, zb = 7.5f / 16.0f;
    const float xs[4] = {0, 1, 1, 0}, ys[4] = {0, 0, 1, 1};
    const float us[4] = {0, 1, 1, 0}, vs[4] = {1, 1, 0, 0};
    for (int side = 0; side < 2; ++side) {
        Quad q;
        for (int i = 0; i < 4; ++i) {
            const int k = side == 0 ? i : 3 - i;
            q.v[i] = MeshVertex{xs[k], ys[k], side == 0 ? zf : zb, us[k], vs[k]};
        }
        q.texture = texture;
        q.color = DyeColor::White;
        q.face = side == 0 ? Direction::South : Direction::North;
        q.shade = 1.0f;
        q.cutout = true;
        q.doubleSided = true;
        q.block = BlockPos{0, 0, 0};
        out.push_back(q);
    }

    const char* name = spriteMaskName(texture);
    if (!name) return;
    const auto it = spriteMasks().find(name);
    if (it == spriteMasks().end()) return;
    const SpriteMask& m = it->second;
    auto opaqueAt = [&](int i, int j) { return i >= 0 && j >= 0 && i < m.w && j < m.h && m.opaque[static_cast<size_t>(j) * m.w + i] != 0; };
    auto edge = [&](float x0, float y0, float z0, float x1, float y1, float z1, float x2, float y2, float z2, float x3, float y3, float z3,
                    float u, float v, Direction face) {
        Quad q;
        q.v[0] = MeshVertex{x0, y0, z0, u, v};
        q.v[1] = MeshVertex{x1, y1, z1, u, v};
        q.v[2] = MeshVertex{x2, y2, z2, u, v};
        q.v[3] = MeshVertex{x3, y3, z3, u, v};
        q.texture = texture;
        q.color = DyeColor::White;
        q.face = face;
        q.shade = 1.0f;
        q.cutout = true;
        q.doubleSided = true;
        q.block = BlockPos{0, 0, 0};
        out.push_back(q);
    };
    for (int j = 0; j < m.h; ++j) {
        for (int i = 0; i < m.w; ++i) {
            if (!opaqueAt(i, j)) continue;
            const float x0 = static_cast<float>(i) / m.w, x1 = static_cast<float>(i + 1) / m.w;
            const float y1 = 1.0f - static_cast<float>(j) / m.h, y0 = 1.0f - static_cast<float>(j + 1) / m.h;
            // The faces map v = 1 - y with y up and rows counted from the top, so row j is at v = (j + 0.5) / h.
            const float u = (i + 0.5f) / m.w, v = (j + 0.5f) / m.h;
            if (!opaqueAt(i - 1, j)) edge(x0, y0, zb, x0, y0, zf, x0, y1, zf, x0, y1, zb, u, v, Direction::West);
            if (!opaqueAt(i + 1, j)) edge(x1, y0, zf, x1, y0, zb, x1, y1, zb, x1, y1, zf, u, v, Direction::East);
            if (!opaqueAt(i, j - 1)) edge(x0, y1, zf, x1, y1, zf, x1, y1, zb, x0, y1, zb, u, v, Direction::Up);
            if (!opaqueAt(i, j + 1)) edge(x0, y0, zb, x1, y0, zb, x1, y0, zf, x0, y0, zf, u, v, Direction::Down);
        }
    }
}

V3 scaleV(V3 v, float sx, float sy, float sz) { return {v.x * sx, v.y * sy, v.z * sz}; }
V3 moveV(V3 v, float x, float y, float z) { return {v.x + x, v.y + y, v.z + z}; }

enum class Display { Sprite, Block };

// The item's own geometry in 0..1 model space and how its model displays (bows and crossbows switch to their
// pulling sprites while drawn: drawTicks >= 0).
void itemGeometry(HeldItem item, DyeColor teamColor, float drawTicks, std::vector<Quad>& quads, Display& display, bool crossbowLoaded = false) {
    display = Display::Sprite;
    switch (item) {
        case HeldItem::Wool: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, BlockState::wool(teamColor), quads); display = Display::Block; break;
        case HeldItem::Tnt: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, teamColor == DyeColor::Blue ? BlockState::tntBlue() : BlockState::tnt(), quads); display = Display::Block; break;
        case HeldItem::Ice: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, BlockState::ice(), quads); display = Display::Block; break;
        case HeldItem::Planks: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, BlockState::planks(teamColor == DyeColor::Blue), quads); display = Display::Block; break;
        case HeldItem::EndStone: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, BlockState::endStone(), quads); display = Display::Block; break;
        case HeldItem::Obsidian: appendBlockQuads(nullptr, BlockPos{0, 0, 0}, BlockState::obsidian(), quads); display = Display::Block; break;
        case HeldItem::FlintAndSteel: appendSprite(Texture::ItemFlintAndSteel, quads); break;
        case HeldItem::Rail:
        case HeldItem::RailUp:
        case HeldItem::RailDown: appendSprite(Texture::Rail, quads); break;
        case HeldItem::Minecart: appendSprite(Texture::ItemMinecart, quads); break;
        case HeldItem::Sword: appendSprite(Texture::ItemSword, quads); break;
        case HeldItem::DiamondAxe: appendSprite(Texture::ItemDiamondAxe, quads); break;
        case HeldItem::DiamondPickaxe: appendSprite(Texture::ItemDiamondPickaxe, quads); break;
        case HeldItem::NetheriteHoe: appendSprite(Texture::ItemNetheriteHoe, quads); break;
        case HeldItem::Mace: appendSprite(Texture::ItemMace, quads); break;
        case HeldItem::WindCharge: appendSprite(Texture::ItemWindCharge, quads); break;
        case HeldItem::EnderPearl: appendSprite(Texture::ItemEnderPearl, quads); break;
        case HeldItem::FireCharge: appendSprite(fireChargeTexture(teamColor), quads); break;
        case HeldItem::SpawnEggZombie: appendSprite(Texture::ItemZombieSpawnEgg, quads); break;
        case HeldItem::SpawnEggRavager: appendSprite(Texture::ItemRavagerSpawnEgg, quads); break;
        case HeldItem::SpawnEggSkeleton: appendSprite(Texture::ItemSkeletonSpawnEgg, quads); break;
        case HeldItem::SpawnEggWitherSkeleton: appendSprite(Texture::ItemWitherSkeletonSpawnEgg, quads); break;
        case HeldItem::SpawnEggCreeper: appendSprite(Texture::ItemCreeperSpawnEgg, quads); break;
        case HeldItem::SpawnEggVindicator: appendSprite(Texture::ItemVindicatorSpawnEgg, quads); break;
        case HeldItem::SpawnEggEnderman: appendSprite(Texture::ItemEndermanSpawnEgg, quads); break;
        case HeldItem::SpawnEggMagmaCube: appendSprite(Texture::ItemMagmaCubeSpawnEgg, quads); break;
        case HeldItem::SpawnEggPiglinBrute: appendSprite(Texture::ItemPiglinBruteSpawnEgg, quads); break;
        case HeldItem::SpawnEggGhast: appendSprite(Texture::ItemGhastSpawnEgg, quads); break;
        case HeldItem::WitherSummon: appendSprite(Texture::ItemWitherSummon, quads); break;
        case HeldItem::SpawnEggChicken: {
            // The mob's own model (a chicken is 0.7 tall), grown and centred into the 0..1 box so it displays like a block.
            MobPose pose;
            pose.position = {0.0, 0.0, 0.0};
            pose.bodyYaw = 180.0f;
            appendMobQuads(MobType::Chicken, pose, quads);
            for (Quad& q : quads)
                for (auto& v : q.v) {
                    v.x = v.x * 1.25f + 0.5f;
                    v.y = v.y * 1.25f + 0.07f;
                    v.z = v.z * 1.25f + 0.5f;
                }
            display = Display::Block;
            break;
        }
        case HeldItem::GoatHorn: appendSprite(Texture::ItemGoatHorn, quads); break;
        case HeldItem::Ladder: appendSprite(Texture::Ladder, quads); break;
        case HeldItem::Bow: {
            appendSprite(bowTexture(drawTicks), quads);
            break;
        }
        case HeldItem::Crossbow: {
            appendSprite(crossbowTexture(drawTicks, crossbowLoaded), quads);
            break;
        }
    }
}

}  // namespace

Texture crossbowTexture(float drawTicks, bool loaded) {
    // The later override wins: charged beats pulling (ItemModelsProperties "pull" is 0 once charged anyway).
    if (loaded) return Texture::ItemCrossbowArrow;
    if (drawTicks < 0.0f) return Texture::ItemCrossbow;
    const float c = drawTicks / static_cast<float>(kCrossbowChargeTicks);
    return c >= 1.0f ? Texture::ItemCrossbowPulling2 : c >= 0.58f ? Texture::ItemCrossbowPulling1 : Texture::ItemCrossbowPulling0;
}

Texture bowTexture(float drawTicks) {
    if (drawTicks < 0.0f) return Texture::ItemBow;
    const float pull = drawTicks * kBowDrawSpeedMultiplier / 20.0f;
    return pull >= 0.9f ? Texture::ItemBowPulling2 : pull >= 0.65f ? Texture::ItemBowPulling1 : Texture::ItemBowPulling0;
}

void appendItemSpriteQuads(Texture texture, std::vector<Quad>& out) {
    appendSprite(texture, out);
}

void setSpriteMask(const std::string& name, int width, int height, const std::vector<unsigned char>& opaque) {
    SpriteMask m;
    m.w = width;
    m.h = height;
    m.opaque = opaque;
    spriteMasks()[name] = m;
}

void appendHeldItemQuads(HeldItem item, DyeColor teamColor, const HeldPose& pose, std::vector<Quad>& out) {
    constexpr float kS = 0.0625f;
    const bool drawing = pose.drawTicks >= 0.0f;

    // ---- the item's own geometry, in 0..1 model space
    std::vector<Quad> quads;
    Display display = Display::Sprite;
    itemGeometry(item, teamColor, pose.drawTicks, quads, display, pose.crossbowLoaded);

    // ---- hand pose parameters (renderItemInFirstPerson, right hand)
    const float sw = pose.swingProgress;
    const float f1 = std::sin(sw * sw * kPi);
    const float f2 = std::sin(std::sqrt(sw) * kPi);
    const float tx = -0.4f * std::sin(std::sqrt(sw) * kPi);
    const float ty = 0.2f * std::sin(std::sqrt(sw) * kPi * 2.0f);
    const float tz = -0.2f * std::sin(sw * kPi);
    const float eq = pose.equipProgress;

    // Bow / crossbow "using item" pose parameters.
    float useScaleZ = 1.0f, useTz = 0.0f, useTy = 0.0f;
    if (drawing && (item == HeldItem::Bow || item == HeldItem::Crossbow)) {
        float f6;
        if (item == HeldItem::Bow) {
            f6 = pose.drawTicks * kBowDrawSpeedMultiplier / 20.0f;
            f6 = (f6 * f6 + f6 * 2.0f) / 3.0f;
        } else {
            f6 = pose.drawTicks / static_cast<float>(kCrossbowChargeTicks);
        }
        if (f6 > 1.0f) f6 = 1.0f;
        if (f6 > 0.1f) useTy = std::sin((pose.drawTicks - 0.1f) * 1.3f) * (f6 - 0.1f) * 0.004f;
        useTz = f6 * 0.04f;
        useScaleZ = 1.0f + f6 * 0.2f;
    }

    for (Quad q : quads) {
        V3 world[4];
        for (int i = 0; i < 4; ++i) {
            V3 m{q.v[i].x - 0.5f, q.v[i].y - 0.5f, q.v[i].z - 0.5f};  // renderItemModel centres the model
            // ItemTransformVec3f.apply: scale, then rotate Z, X, Y, then translate.
            switch (display) {
                case Display::Block:
                    m = scaleV(m, 0.4f, 0.4f, 0.4f);
                    m = rotateAxis(m, Axis::Y, 45.0f);
                    break;
                case Display::Sprite:
                    // firstperson_righthand: item/generated [0, -90, 25]; crossbow.json [-90, 0, -55]. Z, then Y, then X.
                    m = scaleV(m, 0.68f, 0.68f, 0.68f);
                    if (item == HeldItem::Crossbow) {
                        m = rotateAxis(m, Axis::Z, -55.0f);
                        m = rotateAxis(m, Axis::X, -90.0f);
                    } else {
                        m = rotateAxis(m, Axis::Z, 25.0f);
                        m = rotateAxis(m, Axis::Y, -90.0f);
                    }
                    m = moveV(m, 1.13f * kS, 3.2f * kS, 1.13f * kS);
                    break;
            }
            if (drawing && item == HeldItem::Bow) {
                m = rotateAxis(m, Axis::Y, -45.0f);
                m = scaleV(m, 1, 1, useScaleZ);
                m = moveV(m, 0, useTy, useTz);
                m = rotateAxis(m, Axis::Z, -9.785f);
                m = rotateAxis(m, Axis::Y, 35.3f);
                m = rotateAxis(m, Axis::X, -13.935f);
                m = moveV(m, -0.2785682f, 0.18344387f, 0.15731531f);
                m = moveV(m, 0.56f, -0.52f + eq * -0.6f, -0.72f);
            } else if (drawing && item == HeldItem::Crossbow) {
                m = rotateAxis(m, Axis::Y, -45.0f);
                m = scaleV(m, 1, 1, useScaleZ);
                m = moveV(m, 0, useTy, useTz);
                m = rotateAxis(m, Axis::Z, -9.785f);
                m = rotateAxis(m, Axis::Y, 65.3f);
                m = rotateAxis(m, Axis::X, -11.935f);
                m = moveV(m, -0.4785682f, -0.094387f, 0.05731531f);
                m = moveV(m, 0.56f, -0.52f + eq * -0.6f, -0.72f);
            } else {
                // A charged crossbow is held aimed (FirstPersonRenderer: translate -0.641864, rotate Y 10).
                if (pose.crossbowLoaded && sw < 0.001f) {
                    m = rotateAxis(m, Axis::Y, 10.0f);
                    m = moveV(m, -0.641864f, 0, 0);
                }
                // transformFirstPerson, then transformSideFirstPerson, then the swing translation.
                m = rotateAxis(m, Axis::Y, -45.0f);
                m = rotateAxis(m, Axis::X, f2 * -80.0f);
                m = rotateAxis(m, Axis::Z, f2 * -20.0f);
                m = rotateAxis(m, Axis::Y, 45.0f + f1 * -20.0f);
                m = moveV(m, 0.56f, -0.52f + eq * -0.6f, -0.72f);
                m = moveV(m, tx, ty, tz);
            }
            world[i] = m;
            q.v[i].x = m.x;
            q.v[i].y = m.y;
            q.v[i].z = m.z;
        }
        q.block = BlockPos{0, 0, 0};
        out.push_back(q);
    }
}

// ItemCameraTransforms.apply for the third-person right hand: scale, then Quaternion(rotX, rotY, rotZ), which
// turns a point about Z first, then Y, then X, then translate (the JSON's translation is in 1/16 blocks).
void appendThirdPersonItemQuads(HeldItem item, DyeColor teamColor, std::vector<Quad>& out, float drawTicks,
                                bool crossbowLoaded) {
    constexpr float kS = 0.0625f;
    std::vector<Quad> quads;
    Display display;
    itemGeometry(item, teamColor, drawTicks, quads, display, crossbowLoaded);

    // thirdperson_righthand: item/generated, item/handheld, bow, crossbow and block/block.
    struct Disp { float rx, ry, rz, tx, ty, tz, scale; } d{0, 0, 0, 0, 3, 1, 0.55f};
    if (display == Display::Block) d = {75, 45, 0, 0, 2.5f, 0, 0.375f};
    else if (isMeleeHeld(item)) d = {0, -90, 55, 0, 4, 0.5f, 0.85f};
    else if (item == HeldItem::Bow) d = {-80, 260, -40, -1, -2, 2.5f, 0.9f};
    else if (item == HeldItem::Crossbow) d = {-90, 0, -60, 2, 0.1f, -3, 0.9f};

    for (Quad q : quads) {
        for (int i = 0; i < 4; ++i) {
            V3 m{q.v[i].x - 0.5f, q.v[i].y - 0.5f, q.v[i].z - 0.5f};  // renderItem centres the model
            m = scaleV(m, d.scale, d.scale, d.scale);
            m = rotateAxis(m, Axis::Z, d.rz);
            m = rotateAxis(m, Axis::Y, d.ry);
            m = rotateAxis(m, Axis::X, d.rx);
            m = moveV(m, d.tx * kS, d.ty * kS, d.tz * kS);
            // HeldItemLayer.renderArmWithItem: rotate X(-90), rotate Y(180), translate(1/16, 0.125, -0.625).
            m = moveV(m, kS, 0.125f, -0.625f);
            m = rotateAxis(m, Axis::Y, 180.0f);
            m = rotateAxis(m, Axis::X, -90.0f);
            q.v[i].x = m.x;
            q.v[i].y = m.y;
            q.v[i].z = m.z;
        }
        out.push_back(q);
    }
}

}  // namespace steve
