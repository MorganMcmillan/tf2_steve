// AbstractMinecartEntity (1.14.4) server-side movement, for the rideable cart.
// Removed: powered/activator rails, hurt/damage wobble, portal handling,
// cart-on-cart pushing and client interpolation (the engine interpolates).
#include <algorithm>
#include <cmath>

#include "steve/world.h"

namespace steve {

namespace {

// AbstractMinecartEntity.EXITS, indexed by RailShape.
constexpr int kExits[10][2][3] = {
    {{0, 0, -1}, {0, 0, 1}},  {{-1, 0, 0}, {1, 0, 0}}, {{-1, -1, 0}, {1, 0, 0}}, {{-1, 0, 0}, {1, -1, 0}},
    {{0, 0, -1}, {0, -1, 1}}, {{0, -1, -1}, {0, 0, 1}}, {{0, 0, 1}, {1, 0, 0}},   {{0, 0, 1}, {-1, 0, 0}},
    {{0, 0, -1}, {-1, 0, 0}}, {{0, 0, -1}, {1, 0, 0}},
};

constexpr double kSlopeAdjustment = 0.0078125;  // IForgeEntityMinecart.getSlopeAdjustment
constexpr double kMaxSpeed = 0.4;               // AbstractMinecartEntity.getMaxSpeed
// AbstractRailBlock.getRailMaxSpeed is 0.5; raised so steve_cart_speed can go
// faster. Kept under one block per tick so a cart cannot skip a rail cell.
constexpr float kRailMaxSpeed = 0.9f;

int floorInt(double v) { return static_cast<int>(std::floor(v)); }
double horizontalSqr(const Vec3d& v) { return v.x * v.x + v.z * v.z; }
double clampD(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }
float wrapDegrees(float v) {
    v = std::fmod(v, 360.0f);
    if (v >= 180.0f) v -= 360.0f;
    if (v < -180.0f) v += 360.0f;
    return v;
}

}  // namespace

Minecart& SteveWorld::spawnMinecart(const Vec3d& pos) {
    carts_.push_back(std::unique_ptr<Minecart>(new Minecart()));
    Minecart& c = *carts_.back();
    c.id = nextEntityId_++;
    c.pos = pos;
    return c;
}

Minecart* SteveWorld::minecartById(int id) {
    for (auto& c : carts_)
        if (c->id == id) return c.get();
    return nullptr;
}

void Minecart::tick(SteveWorld& world) {
    // AbstractMinecartEntity.tick, server branch.
    if (pos.y < -64.0) {
        removed = true;  // outOfWorld
        return;
    }
    const Vec3d old = pos;
    delta.y += -0.04;

    const int i = floorInt(pos.x);
    int j = floorInt(pos.y);
    const int k = floorInt(pos.z);
    if (world.getBlockState({i, j - 1, k}).isRail()) --j;
    const BlockPos railPos{i, j, k};
    const BlockState state = world.getBlockState(railPos);
    // Minecraft lets a cart off the end of the track roll on as a free box
    // (comeOffTrack); Steve's cart despawns instead, so it never wanders the map.
    if (!state.isRail()) {
        removed = true;
        return;
    }
    moveAlongTrack(world, railPos, state);

    // Facing: yaw follows horizontal motion, flipping instead of spinning 180.
    xRot = 0.0f;
    const double dx = old.x - pos.x, dz = old.z - pos.z;
    if (dx * dx + dz * dz > 0.001) {
        yRot = static_cast<float>(std::atan2(dz, dx) * 180.0 / 3.14159265358979323846);
        if (flipped_) yRot += 180.0f;
    }
    const double turn = wrapDegrees(yRot - yRotO_);
    if (turn < -170.0 || turn >= 170.0) {
        yRot += 180.0f;
        flipped_ = !flipped_;
    }
    yRotO_ = yRot;
}

double Minecart::getMaxSpeedWithRail(const SteveWorld& world) const {
    // IForgeEntityMinecart.getMaxSpeedWithRail
    const int i = floorInt(pos.x);
    int j = floorInt(pos.y);
    const int k = floorInt(pos.z);
    if (world.getBlockState({i, j - 1, k}).isRail()) --j;
    if (!world.getBlockState({i, j, k}).isRail()) return kMaxSpeed;
    return std::min(kRailMaxSpeed, speedCapOnRail_);
}

void Minecart::moveMinecartOnRail(SteveWorld& world, const BlockPos&) {
    // IForgeEntityMinecart.moveMinecartOnRail
    const double slow = hasRider ? 0.75 : 1.0;
    const double cap = getMaxSpeedWithRail(world);
    const Vec3d want{clampD(slow * delta.x, -cap, cap), 0.0, clampD(slow * delta.z, -cap, cap)};
    // Steve's blocks only: rails already sit in cells clear of the map, and map
    // brushes beside or under the track kept snagging the cart.
    const Vec3d moved = world.collide(box(), want, false);
    pos = pos + moved;
    if (moved.x != want.x) delta.x = 0;
    if (moved.z != want.z) delta.z = 0;
}

void Minecart::moveAlongTrack(SteveWorld& world, const BlockPos& railPos, BlockState rail) {
    const Optional<Vec3d> before = getPos(world.grid(), pos.x, pos.y, pos.z);
    pos.y = railPos.y;
    const RailShape shape = rail.railShape();
    const double d0 = kSlopeAdjustment;
    switch (shape) {
        case RailShape::AscendingEast: delta.x -= d0; pos.y += 1; break;
        case RailShape::AscendingWest: delta.x += d0; pos.y += 1; break;
        case RailShape::AscendingNorth: delta.z += d0; pos.y += 1; break;
        case RailShape::AscendingSouth: delta.z -= d0; pos.y += 1; break;
        default: break;
    }

    const auto& exits = kExits[static_cast<int>(shape)];
    double d1 = exits[1][0] - exits[0][0];
    double d2 = exits[1][2] - exits[0][2];
    const double d3 = std::sqrt(d1 * d1 + d2 * d2);
    if (delta.x * d1 + delta.z * d2 < 0.0) {
        d1 = -d1;
        d2 = -d2;
    }
    const double d5 = std::min(2.0, std::sqrt(horizontalSqr(delta)));
    delta = {d5 * d1 / d3, delta.y, d5 * d2 / d3};

    // A rider pushing a (nearly) stopped cart gets it going.
    if (hasRider) {
        const double d6 = horizontalSqr(riderInput);
        const double d8 = horizontalSqr(delta);
        if (d6 > 1.0E-4 && d8 < 0.01) delta = delta + Vec3d{riderInput.x * 0.1, 0.0, riderInput.z * 0.1};
    }

    // Snap onto the track line.
    const double d20 = railPos.x + 0.5 + exits[0][0] * 0.5;
    const double d7 = railPos.z + 0.5 + exits[0][2] * 0.5;
    const double d9 = railPos.x + 0.5 + exits[1][0] * 0.5;
    const double d10 = railPos.z + 0.5 + exits[1][2] * 0.5;
    d1 = d9 - d20;
    d2 = d10 - d7;
    double d11;
    if (d1 == 0.0) {
        pos.x = railPos.x + 0.5;
        d11 = pos.z - railPos.z;
    } else if (d2 == 0.0) {
        pos.z = railPos.z + 0.5;
        d11 = pos.x - railPos.x;
    } else {
        d11 = ((pos.x - d20) * d1 + (pos.z - d7) * d2) * 2.0;
    }
    pos.x = d20 + d1 * d11;
    pos.z = d7 + d2 * d11;

    moveMinecartOnRail(world, railPos);

    if (exits[0][1] != 0 && floorInt(pos.x) - railPos.x == exits[0][0] && floorInt(pos.z) - railPos.z == exits[0][2]) {
        pos.y += exits[0][1];
    } else if (exits[1][1] != 0 && floorInt(pos.x) - railPos.x == exits[1][0] && floorInt(pos.z) - railPos.z == exits[1][2]) {
        pos.y += exits[1][1];
    }

    if (railSpeed_ > 0.0) {
        // Powered-rail behaviour, only gentler: ease up to the rail speed and hold it, heading the way
        // the cart is moving (or along the track when it is stopped).
        const double cur = std::sqrt(horizontalSqr(delta));
        const double mag = std::min(railSpeed_, cur + 0.04);
        if (cur > 1.0E-4) delta = {delta.x / cur * mag, 0.0, delta.z / cur * mag};
        else {
            const double len = std::sqrt(d1 * d1 + d2 * d2);
            if (len > 0.0) delta = {d1 / len * mag, 0.0, d2 / len * mag};
        }
    } else {
        applyNaturalSlowdown();
    }

    // Trade height for speed (slopes).
    const Optional<Vec3d> after = getPos(world.grid(), pos.x, pos.y, pos.z);
    if (after && before) {
        const double d14 = (before->y - after->y) * 0.05;
        const double d15 = std::sqrt(horizontalSqr(delta));
        if (d15 > 0.0) delta = {delta.x * (d15 + d14) / d15, delta.y, delta.z * (d15 + d14) / d15};
        pos.y = after->y;
    }

    // Left the rail's cell: point velocity into the new cell.
    const int j = floorInt(pos.x);
    const int i = floorInt(pos.z);
    if (j != railPos.x || i != railPos.z) {
        const double d23 = std::sqrt(horizontalSqr(delta));
        delta = {d23 * (j - railPos.x), delta.y, d23 * (i - railPos.z)};
    }
}

void Minecart::applyNaturalSlowdown() {
    const double d0 = hasRider ? 0.997 : 0.96;
    delta = {delta.x * d0, 0.0, delta.z * d0};
}

Optional<Vec3d> Minecart::getPos(const BlockGrid& world, double x, double y, double z) {
    const int i = floorInt(x);
    int j = floorInt(y);
    const int k = floorInt(z);
    if (world.getBlockState({i, j - 1, k}).isRail()) --j;
    const BlockState s = world.getBlockState({i, j, k});
    if (!s.isRail()) return none;
    const auto& exits = kExits[static_cast<int>(s.railShape())];
    const double d0 = i + 0.5 + exits[0][0] * 0.5;
    const double d1 = j + 0.0625 + exits[0][1] * 0.5;
    const double d2 = k + 0.5 + exits[0][2] * 0.5;
    const double d3 = i + 0.5 + exits[1][0] * 0.5;
    const double d4 = j + 0.0625 + exits[1][1] * 0.5;
    const double d5 = k + 0.5 + exits[1][2] * 0.5;
    const double d6 = d3 - d0;
    const double d7 = (d4 - d1) * 2.0;
    const double d8 = d5 - d2;
    double d9;
    if (d6 == 0.0) d9 = z - k;
    else if (d8 == 0.0) d9 = x - i;
    else d9 = ((x - d0) * d6 + (z - d2) * d8) * 2.0;
    x = d0 + d6 * d9;
    y = d1 + d7 * d9;
    z = d2 + d8 * d9;
    if (d7 < 0.0) y += 1;
    if (d7 > 0.0) y += 0.5;
    return Vec3d{x, y, z};
}

Optional<Vec3d> Minecart::getPosOffs(const BlockGrid& world, double x, double y, double z, double offset) {
    const int i = floorInt(x);
    int j = floorInt(y);
    const int k = floorInt(z);
    if (world.getBlockState({i, j - 1, k}).isRail()) --j;
    const BlockState s = world.getBlockState({i, j, k});
    if (!s.isRail()) return none;
    y = j;
    if (isAscending(s.railShape())) y = j + 1;
    const auto& exits = kExits[static_cast<int>(s.railShape())];
    double d0 = exits[1][0] - exits[0][0];
    double d1 = exits[1][2] - exits[0][2];
    const double d2 = std::sqrt(d0 * d0 + d1 * d1);
    d0 /= d2;
    d1 /= d2;
    x += d0 * offset;
    z += d1 * offset;
    if (exits[0][1] != 0 && floorInt(x) - i == exits[0][0] && floorInt(z) - k == exits[0][2]) y += exits[0][1];
    else if (exits[1][1] != 0 && floorInt(x) - i == exits[1][0] && floorInt(z) - k == exits[1][2]) y += exits[1][1];
    return getPos(world, x, y, z);
}

}  // namespace steve
