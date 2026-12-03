// Port of IBlockReader.clip / traverseBlocks (1.14.4): a voxel walk from
// `from` to `to` that tests each cell's outline shape.
//
// Only the grid layer is traced here. The engine traces world brushes with
// UTIL_TraceLine and keeps whichever hit is nearer (How Placement Works.md, step 1).
#pragma once

#include <functional>
#include "steve/optional.h"

#include "steve/block_grid.h"
#include "steve/shapes.h"

namespace steve {

// Generic traversal: visit cells in ray order; stop at the first visitor that
// returns a value. Mirrors IBlockReader.traverseBlocks.
Optional<BlockHitResult> traverseBlocks(
    const Vec3d& from, const Vec3d& to,
    const std::function<Optional<BlockHitResult>(const BlockPos&)>& visit);

// RayTraceContext.BlockMode: OUTLINE (crosshair, explosions) or COLLIDER
// (projectiles, which pass through plates and rails).
enum class BlockMode { Outline, Collider };

// IBlockReader.clip, without fluids. Returns a result with miss = true when
// nothing in the grid is hit (BlockRayTraceResult.miss).
BlockHitResult clip(const BlockGrid& grid, const Vec3d& from, const Vec3d& to, BlockMode mode = BlockMode::Outline);

}  // namespace steve
