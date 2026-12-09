#include "steve/placement.h"

namespace steve {

namespace {
// Nudge distance for snapping a brush hit to a cell, in blocks.
constexpr double kSurfaceNudge = 0.01;

AABB cellBox(const BlockPos& p) { return AABB{0, 0, 0, 1, 1, 1}.move(p); }

// How far a block may sink into the surface it is placed against, in blocks.
// The lattice is fixed to the world origin, so a map's floor rarely lands on a
// cell boundary; a block may sink up to this much instead of being refused,
// and otherwise it is pushed out along the surface normal.
constexpr double kMaxSink = 0.5;

// The cell box with the side facing into the surface pulled in by kMaxSink.
AABB sunkCellBox(const BlockPos& p, Direction outward) {
    AABB b = cellBox(p);
    switch (outward) {
        case Direction::Up: b.minY += kMaxSink; break;
        case Direction::Down: b.maxY -= kMaxSink; break;
        case Direction::East: b.minX += kMaxSink; break;
        case Direction::West: b.maxX -= kMaxSink; break;
        case Direction::South: b.minZ += kMaxSink; break;
        case Direction::North: b.maxZ -= kMaxSink; break;
    }
    return b;
}
}  // namespace

BlockPos targetCell(const BlockGrid& grid, const PlacementHit& hit) {
    if (hit.layer == PlacementHit::Layer::Cell) return hit.gridPos;
    if (hit.layer == PlacementHit::Layer::Grid) {
        // BlockItemUseContext: replaceClicked ? clickedPos : clickedPos.relative(face)
        if (grid.getBlockState(hit.gridPos).canBeReplaced()) return hit.gridPos;
        return hit.gridPos.relative(hit.face);
    }
    const Vec3d nudged{hit.location.x + stepX(hit.face) * kSurfaceNudge,
                       hit.location.y + stepY(hit.face) * kSurfaceNudge,
                       hit.location.z + stepZ(hit.face) * kSurfaceNudge};
    return BlockPos::containing(nudged);
}

namespace {

// Whether a rail of this shape climbs as it heads `dir`.
bool railClimbs(BlockState s, Direction dir) {
    if (!s.isRail()) return false;
    switch (s.railShape()) {
        case RailShape::AscendingEast: return dir == Direction::East;
        case RailShape::AscendingWest: return dir == Direction::West;
        case RailShape::AscendingNorth: return dir == Direction::North;
        case RailShape::AscendingSouth: return dir == Direction::South;
        default: return false;
    }
}

// The next rail of a run heading `dir` from the rail at c, following slopes
// both ways (RailState's connections), or false at the end of the run.
bool nextRailInRun(const BlockGrid& grid, const BlockPos& c, Direction dir, BlockPos& next) {
    const BlockPos ahead = c.relative(dir);
    if (railClimbs(grid.getBlockState(c), dir)) {
        next = ahead.above();
        return grid.getBlockState(next).isRail();
    }
    if (grid.getBlockState(ahead).isRail()) {
        next = ahead;
        return true;
    }
    next = ahead.below();
    return railClimbs(grid.getBlockState(next), opposite(dir));
}

}  // namespace

int placementAttempts(const BlockGrid& grid, const PlacementHit& hit, BlockState state, Direction facing,
                      bool crouching, PlacementHit out[2], RailSlope slope, int range) {
    const bool extend = state.is(BlockType::Rail) && !crouching && hit.layer == PlacementHit::Layer::Grid &&
                        grid.getBlockState(hit.gridPos).isRail() && facing != Direction::Up && facing != Direction::Down;
    if (!extend) {
        out[0] = hit;
        return 1;
    }
    // Like Create's PoleHelper (shafts): walk along the run of rails each way and
    // target the cell just past its end, one higher or lower for a slope. The
    // rail logic (RailState.place) then tilts the old end rail into the slope.
    const Direction dirs[2] = {facing, opposite(facing)};
    for (int d = 0; d < 2; ++d) {
        BlockPos last = hit.gridPos, next;
        for (int i = 1; i < range && nextRailInRun(grid, last, dirs[d], next); ++i) last = next;
        const bool climbing = railClimbs(grid.getBlockState(last), dirs[d]);
        BlockPos cell = last.relative(dirs[d]);
        if (climbing) cell = cell.above();  // past the top of a slope
        if (slope == RailSlope::Up && !climbing) cell = cell.above();
        if (slope == RailSlope::Down) cell = cell.below();
        out[d] = hit;
        out[d].layer = PlacementHit::Layer::Cell;
        out[d].gridPos = cell;
        out[d].face = dirs[d];
    }
    return 2;
}

bool ladderCanSurvive(const BlockGrid& grid, const PlacementWorld* world, const BlockPos& cell, Direction facing) {
    const BlockPos wall = cell.relative(opposite(facing));
    return grid.getBlockState(wall).isFullBlock() || (world && world->worldSupportsWall(wall, facing));
}

bool ladderStateForPlacement(const BlockGrid& grid, const PlacementWorld& world, const BlockPos& cell, Direction clickedFace,
                             Direction look, BlockState& out) {
    // The clicked face first (a ladder on a wall faces away from it), then Direction.orderedByNearest's
    // horizontal order: the way Steve looks is the way the wall is, so the ladder faces back at him.
    const Direction order[5] = {clickedFace, opposite(look), Direction::North, Direction::South, Direction::West};
    Direction tried[6];
    int n = 0;
    auto consider = [&](Direction d) {
        if (axisOf(d) == Axis::Y) return false;
        for (int i = 0; i < n; ++i)
            if (tried[i] == d) return false;
        tried[n++] = d;
        if (!ladderCanSurvive(grid, &world, cell, d)) return false;
        out = BlockState::ladder(d);
        return true;
    };
    for (Direction d : order)
        if (consider(d)) return true;
    return consider(Direction::East);
}

BlockState stateForPlacement(BlockType type, DyeColor teamColor) {
    switch (type) {
        case BlockType::Wool: return BlockState::wool(teamColor);
        case BlockType::Tnt: return teamColor == DyeColor::Blue ? BlockState::tntBlue() : BlockState::tnt();
        case BlockType::Ice: return BlockState::ice();
        case BlockType::Planks: return BlockState::planks(teamColor == DyeColor::Blue);
        case BlockType::EndStone: return BlockState::endStone();
        case BlockType::Obsidian: return BlockState::obsidian();
        case BlockType::Rail: return BlockState::rail(RailShape::NorthSouth);
        case BlockType::Ladder: return BlockState::ladder(Direction::North);  // see ladderStateForPlacement
        case BlockType::Air: break;
    }
    return BlockState::air();
}

PlaceResult tryPlace(BlockGrid& grid, const PlacementWorld& world, const PlacementHit& hit, BlockState state,
                     BlockPos* placedAt) {
    BlockPos cell;
    const PlaceResult result = validatePlacement(grid, world, hit, state, &cell, &state);
    if (result != PlaceResult::Placed) return result;
    grid.setBlockState(cell, state);  // BlockItem.placeBlock -> World.setBlock
    if (placedAt) *placedAt = cell;
    return PlaceResult::Placed;
}

PlaceResult validatePlacement(const BlockGrid& grid, const PlacementWorld& world, const PlacementHit& hit,
                              BlockState state, BlockPos* cellOut, BlockState* stateOut) {
    BlockPos cell = targetCell(grid, hit);
    // Brush hit: if the cell is buried in the surface, push it out along the
    // surface normal (up to two cells) instead of refusing.
    bool sunkTest = false;
    if (hit.layer == PlacementHit::Layer::World) {
        sunkTest = true;
        for (int push = 0; push < 2 && world.intersectsWorldGeometry(sunkCellBox(cell, hit.face)); ++push)
            cell = cell.relative(hit.face);
    }
    if (cellOut) *cellOut = cell;

    if (!grid.getBlockState(cell).canBeReplaced()) return PlaceResult::CellOccupied;
    if (world.isPlayerInside(cellBox(cell))) return PlaceResult::PlayerInside;
    if (world.isNoBuildZone(cell)) return PlaceResult::NoBuildZone;
    // Only rails are kept out of world geometry, so a track can never lead out
    // of bounds. Other blocks may overlap it: refusing them made placement too
    // hard in playtesting. The whole cell, not just the shape.
    if (state.isRail() && world.intersectsWorldGeometry(sunkTest ? sunkCellBox(cell, hit.face) : cellBox(cell)))
        return PlaceResult::IntersectsWorld;
    if (state.isLadder() && !ladderStateForPlacement(grid, world, cell, hit.face, hit.look, state)) return PlaceResult::NoSupport;
    if (!world.canAfford(state)) return PlaceResult::CannotAfford;
    if (stateOut) *stateOut = state;
    return PlaceResult::Placed;  // valid; nothing inserted yet
}

}  // namespace steve
