// Port of util.math.AxisAlignedBB (clip) and a reduced util.math.shapes.VoxelShape.
//
// Steve's blocks are each one box or empty, so a Shape is a list of at most
// one box in block-local units (0..1), like Block.box(...) / 16.
#pragma once

#include "steve/optional.h"

#include "steve/direction.h"

namespace steve {

struct AABB {
    double minX, minY, minZ, maxX, maxY, maxZ;

    AABB move(const BlockPos& p) const {
        return {minX + p.x, minY + p.y, minZ + p.z, maxX + p.x, maxY + p.y, maxZ + p.z};
    }
    bool intersects(const AABB& o) const {
        return minX < o.maxX && maxX > o.minX && minY < o.maxY && maxY > o.minY &&
               minZ < o.maxZ && maxZ > o.minZ;
    }
    // Block.box(x1, y1, z1, x2, y2, z2): pixel coordinates (0..16).
    static constexpr AABB box(double x1, double y1, double z1, double x2, double y2, double z2) {
        return {x1 / 16.0, y1 / 16.0, z1 / 16.0, x2 / 16.0, y2 / 16.0, z2 / 16.0};
    }
};

struct BlockHitResult {
    Vec3d location;
    Direction direction = Direction::Up;  // face that was hit
    BlockPos blockPos;
    bool inside = false;
    bool miss = false;
};

struct Shape {
    Optional<AABB> box;  // empty = VoxelShapes.empty()

    bool isEmpty() const { return !box.has_value(); }
    static Shape empty() { return {}; }
    static Shape block() { return {AABB{0, 0, 0, 1, 1, 1}}; }

    // VoxelShape.clip / AxisAlignedBB.clip(Iterable, from, to, pos).
    Optional<BlockHitResult> clip(const Vec3d& from, const Vec3d& to, const BlockPos& pos) const;
};

// AxisAlignedBB.clip(from, to) with the hit face; none on miss.
// tOut receives the fraction along from->to.
Optional<Direction> clipBox(const AABB& box, const Vec3d& from, const Vec3d& to, double& tOut);

}  // namespace steve
