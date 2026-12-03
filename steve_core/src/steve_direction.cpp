#include "steve/direction.h"

#include <limits>
#include <cmath>

namespace steve {

Direction getNearest(double dx, double dy, double dz) {
    // Direction.getNearest(float, float, float); note Java starts at Float.MIN_VALUE
    // (smallest positive float), so a zero vector returns NORTH.
    const float x = static_cast<float>(dx), y = static_cast<float>(dy), z = static_cast<float>(dz);
    Direction best = Direction::North;
    float bestDot = std::numeric_limits<float>::denorm_min();  // Java Float.MIN_VALUE
    for (Direction d : kAllDirections) {
        const float dot = x * stepX(d) + y * stepY(d) + z * stepZ(d);
        if (dot > bestDot) {
            bestDot = dot;
            best = d;
        }
    }
    return best;
}

static std::array<Direction, 6> makeDirectionArray(Direction a, Direction b, Direction c) {
    return {a, b, c, opposite(c), opposite(b), opposite(a)};
}

std::array<Direction, 6> orderedByNearest(float pitchDeg, float yawDeg) {
    constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
    const float pitch = pitchDeg * kDegToRad;
    const float yaw = -yawDeg * kDegToRad;
    const float sinPitch = std::sin(pitch);
    const float cosPitch = std::cos(pitch);
    const float sinYaw = std::sin(yaw);
    const float cosYaw = std::cos(yaw);
    const bool east = sinYaw > 0.0f;
    const bool up = sinPitch < 0.0f;
    const bool south = cosYaw > 0.0f;
    const float xMag = east ? sinYaw : -sinYaw;
    const float yMag = up ? -sinPitch : sinPitch;
    const float zMag = south ? cosYaw : -cosYaw;
    const float xProj = xMag * cosPitch;
    const float zProj = zMag * cosPitch;
    const Direction dx = east ? Direction::East : Direction::West;
    const Direction dy = up ? Direction::Up : Direction::Down;
    const Direction dz = south ? Direction::South : Direction::North;
    if (xMag > zMag) {
        if (yMag > xProj) return makeDirectionArray(dy, dx, dz);
        return zProj > yMag ? makeDirectionArray(dx, dz, dy) : makeDirectionArray(dx, dy, dz);
    }
    if (yMag > zProj) return makeDirectionArray(dy, dz, dx);
    return xProj > yMag ? makeDirectionArray(dz, dx, dy) : makeDirectionArray(dz, dy, dx);
}

BlockPos BlockPos::containing(const Vec3d& v) {
    return {static_cast<int>(std::floor(v.x)), static_cast<int>(std::floor(v.y)),
            static_cast<int>(std::floor(v.z))};
}

}  // namespace steve
