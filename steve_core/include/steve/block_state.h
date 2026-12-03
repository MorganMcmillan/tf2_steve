// Adaptation of net.minecraft.block.BlockState / state.StateContainer / block.Blocks.
//
// Minecraft builds every state from generic properties at startup. Steve only
// has a handful of blocks, so each state is a fixed 16-bit id in a static table:
//   0            air
//   1..16        wool (DyeColor order)
//   17           TNT
//   18, 19       wooden pressure plate (unpowered, powered)
//   20..29       rail (RailShape order)
#pragma once

#include <cstdint>

#include "steve/shapes.h"

namespace steve {

enum class BlockType : uint8_t { Air, Wool, Tnt, PressurePlate, Rail };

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
    static constexpr Id kCount = 30;  // total registered states (the "global palette")

    constexpr BlockState() = default;
    static constexpr BlockState fromId(Id id) { return BlockState(id); }

    static constexpr BlockState air() { return BlockState(0); }
    static constexpr BlockState wool(DyeColor c) { return BlockState(1 + static_cast<Id>(c)); }
    static constexpr BlockState tnt() { return BlockState(17); }
    static constexpr BlockState pressurePlate(bool powered) { return BlockState(powered ? 19 : 18); }
    static constexpr BlockState rail(RailShape s) { return BlockState(20 + static_cast<Id>(s)); }

    constexpr Id id() const { return id_; }

    constexpr BlockType type() const {
        return id_ == 0 ? BlockType::Air
             : id_ <= 16 ? BlockType::Wool
             : id_ == 17 ? BlockType::Tnt
             : id_ <= 19 ? BlockType::PressurePlate
             : BlockType::Rail;
    }

    constexpr bool isAir() const { return id_ == 0; }
    constexpr bool is(BlockType t) const { return type() == t; }

    // Property accessors (BlockState.getValue). Only valid for the matching type.
    constexpr DyeColor color() const { return static_cast<DyeColor>(id_ - 1); }
    constexpr bool powered() const { return id_ == 19; }
    constexpr RailShape railShape() const { return static_cast<RailShape>(id_ - 20); }

    // Material.isReplaceable: only air is replaceable among Steve's blocks.
    constexpr bool canBeReplaced() const { return isAir(); }

    // Block.isCollisionShapeFullBlock / canSupportRigidBlock for the block above.
    constexpr bool isFullBlock() const { return is(BlockType::Wool) || is(BlockType::Tnt); }
    constexpr bool isRail() const { return is(BlockType::Rail); }

    // Block.Properties.strength(...) hardness: wool 0.8, rail 0.7, wooden pressure plate 0.5, TNT 0 (instabreak).
    constexpr float hardness() const {
        return is(BlockType::Wool) ? 0.8f
             : is(BlockType::Rail) ? 0.7f
             : is(BlockType::PressurePlate) ? 0.5f
             : 0.0f;
    }

    // Block.Properties.strength(...) in Blocks.java: wool 0.8, rail 0.7,
    // wooden pressure plate 0.5, TNT instabreak (0).
    constexpr float explosionResistance() const {
        return is(BlockType::Wool) ? 0.8f
             : is(BlockType::Rail) ? 0.7f
             : is(BlockType::PressurePlate) ? 0.5f
             : 0.0f;
    }

    // FireBlock.bootStrap: setFlammable(WOOL, 30, 60), setFlammable(TNT, 15, 100).
    // flameOdds = how strongly it spreads fire to nearby air (FireBlock.getFireOdds);
    // burnOdds = how quickly it is consumed (FireBlock.tryCatchFire).
    constexpr int flameOdds() const { return is(BlockType::Wool) ? 30 : is(BlockType::Tnt) ? 15 : 0; }
    constexpr int burnOdds() const { return is(BlockType::Wool) ? 60 : is(BlockType::Tnt) ? 100 : 0; }
    constexpr bool isFlammable() const { return burnOdds() > 0; }

    // Redstone: pressure plates are the only signal source.
    constexpr bool isSignalSource() const { return is(BlockType::PressurePlate); }
    // AbstractPressurePlateBlock.getSignal: 15 while powered.
    constexpr int signal() const { return powered() ? 15 : 0; }
    // Block.isRedstoneConductor: solid-blocking material, full collision cube,
    // not a source. Wool qualifies; TNT's material is notSolidBlocking.
    constexpr bool isRedstoneConductor() const { return is(BlockType::Wool); }

    // Hides the neighbouring face when rendering (BlockState.canOcclude).
    constexpr bool canOcclude() const { return isFullBlock(); }

    // getShape(): what rays and the crosshair hit.
    Shape outlineShape() const;
    // getCollisionShape(): what players and projectiles collide with.
    // Plates and rails have no collision, as in Minecraft.
    Shape collisionShape() const;

    constexpr bool operator==(BlockState o) const { return id_ == o.id_; }
    constexpr bool operator!=(BlockState o) const { return id_ != o.id_; }

private:
    constexpr explicit BlockState(Id id) : id_(id) {}
    Id id_ = 0;
};

}  // namespace steve
