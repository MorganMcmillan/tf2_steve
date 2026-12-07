// Placement: item.BlockItemUseContext / ItemUseContext and the decompilable
// parts of item.BlockItem (getPlacementState -> canPlace -> placeBlock),
// following How Placement Works.md.
//
// BlockItem.place: canPlace (cell replaceable) -> getPlacementState ->
// BlockItem.canPlace (isUnobstructed) -> placeBlock.
// The engine-side checks from How Placement Works.md (no-build zones, world
// geometry for rails, metal) slot in between, cheapest first.
#pragma once

#include "steve/block_grid.h"
#include "steve/shapes.h"

namespace steve {

// Engine hooks. All boxes are in grid space (block units).
class PlacementWorld {
public:
    virtual ~PlacementWorld() = default;
    // Any living player's hull overlaps the box (either team).
    virtual bool isPlayerInside(const AABB& box) const = 0;
    // func_nobuild, respawn rooms, outside playable bounds, etc.
    virtual bool isNoBuildZone(const BlockPos& cell) const = 0;
    // Box trace against world brushes and static props. Pushes a brush-hit cell
    // out of the surface, and refuses rails that would overlap geometry.
    virtual bool intersectsWorldGeometry(const AABB& box) const = 0;
    // A brush directly below `cell` gives a solid top face, so a rail can sit in `cell`.
    virtual bool worldSupportsFloor(const BlockPos& cell) const = 0;
    // A brush covers the side of `cell` that `face` points at, so a ladder can hang on it (LadderBlock.canAttachTo).
    virtual bool worldSupportsWall(const BlockPos& /*cell*/, Direction /*face*/) const { return false; }
    // Enough metal for the block.
    virtual bool canAfford(BlockState state) const = 0;
};

enum class PlaceResult {
    Placed,
    CellOccupied,      // target cell is not replaceable
    PlayerInside,
    NoBuildZone,
    IntersectsWorld,    // rails only
    NoSupport,          // a ladder with no wall to hang on
    CannotAfford,
};

// Where the crosshair is pointing, from whichever layer the engine's trace
// found nearer (How Placement Works.md, step 1).
struct PlacementHit {
    // Cell: no hit, gridPos is the cell itself (a rail extension's target).
    enum class Layer { Grid, World, Cell } layer;
    Vec3d location;      // grid space
    Direction face;      // face hit; for a brush, getNearest(surface normal)
    BlockPos gridPos;    // Layer::Grid: the block that was hit; Layer::Cell: the target cell
    Direction look = Direction::North;  // the horizontal way Steve faces (ladders face back at him)
};

// How many rails of a run a rail extension walks along before giving up, by
// default (Create's placementAssistRange; the game sets it with steve_rail_range).
constexpr int kRailPlacementRange = 32;

// The rail items: plain rails extend a run level; up-rails and down-rails
// extend it one block higher or lower, making a slope.
enum class RailSlope { Flat, Up, Down };

// The hits to try placing at, in order. Usually just `hit`. A rail aimed at an
// existing rail while not crouching extends the track instead, like Create's
// shaft placement: follow the run of rails (slopes included) the way Steve
// faces (`facing`, horizontal) and place just past its end (raised or lowered
// by `slope`), else past its end the other way; each run walk covers at most
// `range` rails. If neither is valid nothing is placed.
// Returns how many were written to `out`.
int placementAttempts(const BlockGrid& grid, const PlacementHit& hit, BlockState state, Direction facing,
                      bool crouching, PlacementHit out[2], RailSlope slope = RailSlope::Flat,
                      int range = kRailPlacementRange);

// LadderBlock.canSurvive: the block behind a ladder (opposite its facing) has a full face toward it.
// `world` is null where only Steve's own blocks count.
bool ladderCanSurvive(const BlockGrid& grid, const PlacementWorld* world, const BlockPos& cell, Direction facing);

// LadderBlock.getStateForPlacement: the horizontal facing nearest the way Steve looks (`look`, horizontal
// first), preferring the face he clicked, at which the ladder can hang. Returns false if it can hang nowhere.
bool ladderStateForPlacement(const BlockGrid& grid, const PlacementWorld& world, const BlockPos& cell, Direction clickedFace,
                             Direction look, BlockState& out);

// Step 2: the cell a block would go into (BlockItemUseContext.getClickedPos).
// Grid hit: the clicked block's cell if replaceable, else the neighbour on the
// clicked face. World hit: nudge the hit point out along the face and snap.
BlockPos targetCell(const BlockGrid& grid, const PlacementHit& hit);

// Block.getStateForPlacement for Steve's blocks. Rails start NORTH_SOUTH, the
// default state; RailState connection logic (§7) adjusts it later.
BlockState stateForPlacement(BlockType type, DyeColor teamColor);

// Step 3 only: run every check without inserting. Returns Placed when the
// block may go in *cellOut. SteveWorld::tryPlace uses this so placement also
// runs onPlace logic (rail connections).
// A ladder's facing is chosen here: *stateOut (if given) is the state that goes in.
PlaceResult validatePlacement(const BlockGrid& grid, const PlacementWorld& world, const PlacementHit& hit,
                              BlockState state, BlockPos* cellOut, BlockState* stateOut = nullptr);

// Steps 3-4 on a bare grid: validate, cheapest check first, then insert.
// Only `grid` changes; the engine rebuilds and sends dirty sections afterwards.
PlaceResult tryPlace(BlockGrid& grid, const PlacementWorld& world, const PlacementHit& hit, BlockState state,
                     BlockPos* placedAt = nullptr);

}  // namespace steve
