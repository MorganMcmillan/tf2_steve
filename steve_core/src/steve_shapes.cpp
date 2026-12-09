#include "steve/shapes.h"

#include "steve/block_state.h"

namespace steve {

namespace {

constexpr double kEpsilon = 1.0E-7;

// AxisAlignedBB.clipPoint. Axes are passed rotated so one routine handles all
// three: (d0 is the stepping axis, d1/d2 the other two).
Optional<Direction> clipPoint(double& t, Optional<Direction> current, double d0, double d1,
                                   double d2, double plane, double min1, double max1, double min2,
                                   double max2, Direction face, double s0, double s1, double s2) {
    const double hitT = (plane - s0) / d0;
    const double p1 = s1 + hitT * d1;
    const double p2 = s2 + hitT * d2;
    if (0.0 < hitT && hitT < t && min1 - kEpsilon < p1 && p1 < max1 + kEpsilon &&
        min2 - kEpsilon < p2 && p2 < max2 + kEpsilon) {
        t = hitT;
        return face;
    }
    return current;
}

// AxisAlignedBB.getDirection
Optional<Direction> getDirection(const AABB& b, const Vec3d& s, double& t,
                                      Optional<Direction> current, double dx, double dy,
                                      double dz) {
    if (dx > kEpsilon) {
        current = clipPoint(t, current, dx, dy, dz, b.minX, b.minY, b.maxY, b.minZ, b.maxZ, Direction::West, s.x, s.y, s.z);
    } else if (dx < -kEpsilon) {
        current = clipPoint(t, current, dx, dy, dz, b.maxX, b.minY, b.maxY, b.minZ, b.maxZ, Direction::East, s.x, s.y, s.z);
    }
    if (dy > kEpsilon) {
        current = clipPoint(t, current, dy, dz, dx, b.minY, b.minZ, b.maxZ, b.minX, b.maxX, Direction::Down, s.y, s.z, s.x);
    } else if (dy < -kEpsilon) {
        current = clipPoint(t, current, dy, dz, dx, b.maxY, b.minZ, b.maxZ, b.minX, b.maxX, Direction::Up, s.y, s.z, s.x);
    }
    if (dz > kEpsilon) {
        current = clipPoint(t, current, dz, dx, dy, b.minZ, b.minX, b.maxX, b.minY, b.maxY, Direction::North, s.z, s.x, s.y);
    } else if (dz < -kEpsilon) {
        current = clipPoint(t, current, dz, dx, dy, b.maxZ, b.minX, b.maxX, b.minY, b.maxY, Direction::South, s.z, s.x, s.y);
    }
    return current;
}

}  // namespace

Optional<Direction> clipBox(const AABB& box, const Vec3d& from, const Vec3d& to, double& tOut) {
    double t = 1.0;
    const Vec3d d = to - from;
    auto face = getDirection(box, from, t, none, d.x, d.y, d.z);
    if (face) tOut = t;
    return face;
}

Optional<BlockHitResult> Shape::clip(const Vec3d& from, const Vec3d& to, const BlockPos& pos) const {
    if (isEmpty()) return none;
    // VoxelShape.clip: if a point 0.1% along the ray is inside the shape, report
    // an "inside" hit there on the face opposite the ray direction.
    const AABB world = box->move(pos);
    const Vec3d d = to - from;
    if (d.x * d.x + d.y * d.y + d.z * d.z < kEpsilon) return none;
    const Vec3d probe = from + d * 0.001;
    if (probe.x >= world.minX && probe.x < world.maxX && probe.y >= world.minY && probe.y < world.maxY &&
        probe.z >= world.minZ && probe.z < world.maxZ) {
        return BlockHitResult{probe, opposite(getNearest(d.x, d.y, d.z)), pos, true, false};
    }
    double t = 1.0;
    auto face = getDirection(world, from, t, none, d.x, d.y, d.z);
    if (!face) return none;
    return BlockHitResult{from + d * t, *face, pos, false, false};
}

// --- Shapes per state (block/*.java static VoxelShapes) ---

Shape BlockState::outlineShape() const {
    switch (type()) {
        case BlockType::Air: return Shape::empty();
        case BlockType::Wool:
        case BlockType::Tnt:
        case BlockType::Ice:
        case BlockType::Planks:
        case BlockType::EndStone:
        case BlockType::Obsidian: return Shape::block();
        case BlockType::Rail:
            // AbstractRailBlock.HALF_BLOCK_AABB / FLAT_AABB
            return {isAscending(railShape()) ? AABB::box(0, 0, 0, 16, 8, 16) : AABB::box(0, 0, 0, 16, 2, 16)};
        case BlockType::Ladder:
            // LadderBlock.EAST_AABB .. NORTH_AABB: a 3/16 slab against the wall behind it.
            switch (facing()) {
                case Direction::North: return {AABB::box(0, 0, 13, 16, 16, 16)};
                case Direction::South: return {AABB::box(0, 0, 0, 16, 16, 3)};
                case Direction::West: return {AABB::box(13, 0, 0, 16, 16, 16)};
                default: return {AABB::box(0, 0, 0, 3, 16, 16)};
            }
    }
    return Shape::empty();
}

Shape BlockState::collisionShape() const {
    return isFullBlock() ? Shape::block() : Shape::empty();
}

}  // namespace steve
