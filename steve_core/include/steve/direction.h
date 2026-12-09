// Port of net.minecraft.util.Direction, net.minecraft.util.math.BlockPos (1.14.4).
//
// Coordinates follow Minecraft's convention (X east, Y up, Z south) so ported
// code reads like the Java. The engine adapter maps Source space to grid space:
//   grid(x, y, z) = (source.x, source.z, -source.y) / BLOCK_SIZE_HU
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>

namespace steve {

struct Vec3d {
    double x = 0, y = 0, z = 0;
    Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
    bool operator==(const Vec3d& o) const { return x == o.x && y == o.y && z == o.z; }
    double distanceToSqr(const Vec3d& o) const {
        const double dx = x - o.x, dy = y - o.y, dz = z - o.z;
        return dx * dx + dy * dy + dz * dz;
    }
};

// Order and ids match Direction.java: DOWN, UP, NORTH, SOUTH, WEST, EAST.
enum class Direction : uint8_t { Down = 0, Up, North, South, West, East };
enum class Axis : uint8_t { X, Y, Z };

constexpr std::array<Direction, 6> kAllDirections = {
    Direction::Down, Direction::Up, Direction::North,
    Direction::South, Direction::West, Direction::East};

constexpr int stepX(Direction d) { return d == Direction::West ? -1 : d == Direction::East ? 1 : 0; }
constexpr int stepY(Direction d) { return d == Direction::Down ? -1 : d == Direction::Up ? 1 : 0; }
constexpr int stepZ(Direction d) { return d == Direction::North ? -1 : d == Direction::South ? 1 : 0; }

constexpr Direction opposite(Direction d) {
    return static_cast<Direction>(static_cast<uint8_t>(d) ^ 1u);
}

constexpr Axis axisOf(Direction d) {
    return (d == Direction::Down || d == Direction::Up) ? Axis::Y
         : (d == Direction::North || d == Direction::South) ? Axis::Z
         : Axis::X;
}

// Direction.getNearest(float, float, float)
Direction getNearest(double x, double y, double z);

// Direction.orderedByNearest(Entity): pitch/yaw in degrees, Minecraft convention
// (yaw 0 = south, pitch positive = looking down).
std::array<Direction, 6> orderedByNearest(float pitchDeg, float yawDeg);

struct BlockPos {
    int x = 0, y = 0, z = 0;

    BlockPos relative(Direction d, int n = 1) const {
        return {x + stepX(d) * n, y + stepY(d) * n, z + stepZ(d) * n};
    }
    BlockPos below() const { return relative(Direction::Down); }
    BlockPos above() const { return relative(Direction::Up); }
    Vec3d center() const { return {x + 0.5, y + 0.5, z + 0.5}; }

    bool operator==(const BlockPos& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const BlockPos& o) const { return !(*this == o); }

    // new BlockPos(Vec3d): floor each component.
    static BlockPos containing(const Vec3d& v);
};

struct BlockPosHash {
    size_t operator()(const BlockPos& p) const noexcept {
        uint64_t h = static_cast<uint32_t>(p.x);
        h = h * 0x9E3779B97F4A7C15ull ^ static_cast<uint32_t>(p.y);
        h = h * 0x9E3779B97F4A7C15ull ^ static_cast<uint32_t>(p.z);
        return static_cast<size_t>(h);
    }
};

}  // namespace steve
