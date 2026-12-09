// Adaptation of net.minecraft.block.BlockState / state.StateContainer / block.Blocks.
//
// Minecraft builds every state from generic properties at startup. Steve only
// has a handful of blocks, so each state is a fixed 16-bit id in a static table:
//   0            air
//   1..16        wool (DyeColor order)
//   17           TNT
//   18..27       rail (RailShape order)
//   28           BLU TNT: TNT in every way, only drawn blue (RED, the stock look, is 17)
//   29..32       ladder (facing north, south, west, east)
//   33           ice
//   34, 35       crimson planks (RED), warped planks (BLU): planks in every way, only drawn in the team's colour
//   36           end stone
//   37           obsidian
#pragma once

#include <cstdint>

#include "steve/shapes.h"

namespace steve {

enum class BlockType : uint8_t { Air, Wool, Tnt, Rail, Ladder, Ice, Planks, EndStone, Obsidian };

// item.DyeColor order.
enum class DyeColor : uint8_t {
    White, Orange, Magenta, LightBlue, Yellow, Lime, Pink, Gray,
    LightGray, Cyan, Purple, Blue, Brown, Green, Red, Black
};

// state.properties.RailShape order.
enum class RailShape : uint8_t {
    NorthSouth, EastWest,
    AscendingEast, AscendingWest, AscendingNorth, AscendingSouth,
    SouthEast, SouthWest, NorthWest, NorthEast
};

constexpr bool isAscending(RailShape s) {
    return s >= RailShape::AscendingEast && s <= RailShape::AscendingSouth;
}

class BlockState {
public:
    using Id = uint16_t;
    static constexpr Id kCount = 38;  // total registered states (the "global palette")

    constexpr BlockState() = default;
    static constexpr BlockState fromId(Id id) { return BlockState(id); }

    static constexpr BlockState air() { return BlockState(0); }
    static constexpr BlockState wool(DyeColor c) { return BlockState(1 + static_cast<Id>(c)); }
    static constexpr BlockState tnt() { return BlockState(17); }
    static constexpr BlockState rail(RailShape s) { return BlockState(18 + static_cast<Id>(s)); }
    static constexpr BlockState tntBlue() { return BlockState(28); }
    // LadderBlock.FACING: the side the ladder faces (away from the wall it hangs on); horizontal only.
    static constexpr BlockState ladder(Direction facing) { return BlockState(29 + static_cast<Id>(facing) - 2); }

    static constexpr BlockState ice() { return BlockState(33); }
    // Crimson planks for RED, warped planks for BLU.
    static constexpr BlockState planks(bool blue) { return BlockState(blue ? 35 : 34); }
    static constexpr BlockState endStone() { return BlockState(36); }
    static constexpr BlockState obsidian() { return BlockState(37); }

    constexpr Id id() const { return id_; }

    constexpr BlockType type() const {
        return id_ == 0 ? BlockType::Air
             : id_ <= 16 ? BlockType::Wool
             : id_ == 17 || id_ == 28 ? BlockType::Tnt
             : id_ >= 37 ? BlockType::Obsidian
             : id_ == 36 ? BlockType::EndStone
             : id_ >= 34 ? BlockType::Planks
             : id_ == 33 ? BlockType::Ice
             : id_ >= 29 ? BlockType::Ladder
             : BlockType::Rail;
    }

    constexpr bool isAir() const { return id_ == 0; }
    constexpr bool is(BlockType t) const { return type() == t; }

    // Property accessors (BlockState.getValue). Only valid for the matching type.
    constexpr DyeColor color() const { return static_cast<DyeColor>(id_ - 1); }
    constexpr bool isBlueTnt() const { return id_ == 28; }
    constexpr bool isWarpedPlanks() const { return id_ == 35; }
    constexpr RailShape railShape() const { return static_cast<RailShape>(id_ - 18); }
    constexpr Direction facing() const { return static_cast<Direction>(id_ - 29 + 2); }

    // Material.isReplaceable: only air is replaceable among Steve's blocks.
    constexpr bool canBeReplaced() const { return isAir(); }

    // Block.isCollisionShapeFullBlock / canSupportRigidBlock for the block above.
    constexpr bool isFullBlock() const {
        return is(BlockType::Wool) || is(BlockType::Tnt) || is(BlockType::Ice) || is(BlockType::Planks) ||
               is(BlockType::EndStone) || is(BlockType::Obsidian);
    }
    constexpr bool isRail() const { return is(BlockType::Rail); }
    constexpr bool isLadder() const { return is(BlockType::Ladder); }

    // Block.Properties.strength(...) in Blocks.java: wool 0.8, rail 0.7, ladder 0.4, TNT instabreak (0).
    // Ice, planks, end stone and obsidian are not Minecraft's numbers: they scale with the block's HP
    // (0.8 per 100, like wool), so Steve's TNT and tools can still get through obsidian.
    constexpr float hardness() const {
        return is(BlockType::Wool) ? 0.8f
             : is(BlockType::Rail) ? 0.7f
             : is(BlockType::Ladder) ? 0.4f
             : is(BlockType::Ice) ? 0.2f
             : is(BlockType::Planks) ? 1.2f
             : is(BlockType::EndStone) ? 2.4f
             : is(BlockType::Obsidian) ? 8.0f
             : 0.0f;
    }

    // Blocks.java gives these the same number as their hardness.
    constexpr float explosionResistance() const { return hardness(); }

    // FireBlock.bootStrap: setFlammable(WOOL, 30, 60), setFlammable(TNT, 15, 100).
    // flameOdds = how strongly it spreads fire to nearby air (FireBlock.getFireOdds);
    // burnOdds = how quickly it is consumed (FireBlock.tryCatchFire).
    // The team planks only look like nether planks: they burn like oak planks, setFlammable(PLANKS, 5, 20).
    constexpr int flameOdds() const { return is(BlockType::Wool) ? 30 : is(BlockType::Tnt) ? 15 : is(BlockType::Planks) ? 5 : 0; }
    constexpr int burnOdds() const { return is(BlockType::Wool) ? 60 : is(BlockType::Tnt) ? 100 : is(BlockType::Planks) ? 20 : 0; }
    constexpr bool isFlammable() const { return burnOdds() > 0; }

    // Hides the neighbouring face when rendering (BlockState.canOcclude).
    constexpr bool canOcclude() const { return isFullBlock(); }

    // getShape(): what rays and the crosshair hit.
    Shape outlineShape() const;
    // getCollisionShape(): what players and projectiles collide with.
    // Rails have no collision, as in Minecraft.
    Shape collisionShape() const;

    constexpr bool operator==(BlockState o) const { return id_ == o.id_; }
    constexpr bool operator!=(BlockState o) const { return id_ != o.id_; }

private:
    constexpr explicit BlockState(Id id) : id_(id) {}
    Id id_ = 0;
};

}  // namespace steve
