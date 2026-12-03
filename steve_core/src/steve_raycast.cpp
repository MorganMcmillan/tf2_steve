#include "steve/raycast.h"

#include <cfloat>
#include <cmath>

namespace steve {

namespace {
double lerp(double t, double a, double b) { return a + t * (b - a); }
int sign(double v) { return v == 0.0 ? 0 : (v > 0.0 ? 1 : -1); }
double frac(double v) { return v - std::floor(v); }
}  // namespace

Optional<BlockHitResult> traverseBlocks(
    const Vec3d& from, const Vec3d& to,
    const std::function<Optional<BlockHitResult>(const BlockPos&)>& visit) {
    if (from == to) return none;

    // Pull both ends inward by 1e-7 so a ray that starts or ends exactly on a
    // cell boundary does not touch the neighbouring cell.
    const double endX = lerp(-1.0E-7, to.x, from.x);
    const double endY = lerp(-1.0E-7, to.y, from.y);
    const double endZ = lerp(-1.0E-7, to.z, from.z);
    const double startX = lerp(-1.0E-7, from.x, to.x);
    const double startY = lerp(-1.0E-7, from.y, to.y);
    const double startZ = lerp(-1.0E-7, from.z, to.z);

    int x = static_cast<int>(std::floor(startX));
    int y = static_cast<int>(std::floor(startY));
    int z = static_cast<int>(std::floor(startZ));
    if (auto hit = visit({x, y, z})) return hit;

    const double dx = endX - startX;
    const double dy = endY - startY;
    const double dz = endZ - startZ;
    const int sx = sign(dx), sy = sign(dy), sz = sign(dz);
    const double tDeltaX = sx == 0 ? DBL_MAX : sx / dx;
    const double tDeltaY = sy == 0 ? DBL_MAX : sy / dy;
    const double tDeltaZ = sz == 0 ? DBL_MAX : sz / dz;
    double tMaxX = tDeltaX * (sx > 0 ? 1.0 - frac(startX) : frac(startX));
    double tMaxY = tDeltaY * (sy > 0 ? 1.0 - frac(startY) : frac(startY));
    double tMaxZ = tDeltaZ * (sz > 0 ? 1.0 - frac(startZ) : frac(startZ));

    while (tMaxX <= 1.0 || tMaxY <= 1.0 || tMaxZ <= 1.0) {
        if (tMaxX < tMaxY) {
            if (tMaxX < tMaxZ) {
                x += sx;
                tMaxX += tDeltaX;
            } else {
                z += sz;
                tMaxZ += tDeltaZ;
            }
        } else if (tMaxY < tMaxZ) {
            y += sy;
            tMaxY += tDeltaY;
        } else {
            z += sz;
            tMaxZ += tDeltaZ;
        }
        if (auto hit = visit({x, y, z})) return hit;
    }
    return none;
}

BlockHitResult clip(const BlockGrid& grid, const Vec3d& from, const Vec3d& to, BlockMode mode) {
    auto hit = traverseBlocks(from, to, [&](const BlockPos& pos) -> Optional<BlockHitResult> {
        const BlockState s = grid.getBlockState(pos);
        return (mode == BlockMode::Outline ? s.outlineShape() : s.collisionShape()).clip(from, to, pos);
    });
    if (hit) return *hit;
    const Vec3d back = from - to;
    return BlockHitResult{to, getNearest(back.x, back.y, back.z), BlockPos::containing(to), false, true};
}

}  // namespace steve
