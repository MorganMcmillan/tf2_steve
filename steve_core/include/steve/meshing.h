// Per-section meshes the engine builds from the grid when a section is dirty.
//
// Collision (new code; Minecraft has no equivalent): full blocks merged into
// as few boxes as possible. The engine turns each box into a convex and
// builds one CPhysCollide per section.
//
// Render (adapted from ChunkRender.compile, BlockModelRenderer, FaceBakery
// and the block model JSONs): quads with hidden faces culled
// (Block.shouldRenderFace) and Minecraft's per-face shading.
#pragma once

#include <array>
#include <vector>

#include "steve/block_grid.h"
#include "steve/shapes.h"

namespace steve {

// Merged collision boxes for one section, in grid space.
std::vector<AABB> buildSectionCollision(const BlockGrid& grid, const BlockPos& sectionPos);

// Texture names follow assets/minecraft/textures/block/.
enum class Texture : uint8_t {
    Wool,        // wool_<color>; see Quad::color
    TntSide, TntTop, TntBottom,
    Rail,        // rail
    RailCorner,  // rail_corner
    Fire0,       // fire_0 (animated)
    Fire1,       // fire_1 (animated)
    Minecart,    // entity/minecart (64x32 model texture)
    Steve,       // entity/steve (64x64 player skin)
    Arrow,       // entity/projectiles/arrow (32x32)
    // First-person item sprites (textures/item): materials steve/items/<name>.
    ItemSword, ItemBow, ItemBowPulling0, ItemBowPulling1, ItemBowPulling2,
    ItemCrossbow, ItemCrossbowPulling0, ItemCrossbowPulling1, ItemCrossbowPulling2, ItemCrossbowArrow,
    ItemMinecart, ItemFlintAndSteel,
    ItemEnderPearl,                          // ender_pearl
    ItemFireChargeRed, ItemFireChargeBlu,    // fire_charge, team recolours (tools/recolor_team_assets.py)
    // Mobs (mobs.h): entity textures in each team's colours; Quad::color picks red or blue.
    Zombie,                                  // entity/zombie/zombie (64x64)
    ItemZombieSpawnEgg,                      // spawn_egg + spawn_egg_overlay tinted with the egg's colours
    Ravager,                                 // entity/illager/ravager (128x128)
    ItemRavagerSpawnEgg,
    Skeleton,                                // entity/skeleton/skeleton (64x32)
    WitherSkeleton,                          // entity/skeleton/wither_skeleton (64x32)
    Creeper,                                 // entity/creeper/creeper (64x32)
    Vindicator,                              // entity/illager/vindicator (64x64)
    ItemSkeletonSpawnEgg, ItemWitherSkeletonSpawnEgg, ItemCreeperSpawnEgg, ItemVindicatorSpawnEgg,
    Enderman, MagmaCube, PiglinBrute,        // entity/enderman/enderman (with the eyes layer drawn in), entity/slime/magmacube, entity/piglin/piglin_brute
    ItemEndermanSpawnEgg, ItemMagmaCubeSpawnEgg, ItemPiglinBruteSpawnEgg, ItemGoldenAxe,
    ItemStoneSword, ItemIronAxe, ItemDiamondAxe, ItemDiamondPickaxe, ItemNetheriteHoe, ItemMace, ItemWindCharge,             // held by the wither skeleton and the vindicator
    Ghast, GhastShooting,                    // entity/ghast/ghast, ghast_shooting (64x32)
    Wither, WitherInvulnerable,              // entity/wither/wither, wither_invulnerable (64x64)
    WitherArmor,                             // entity/wither/wither_armor: the shield, drawn additively
    WindCharge,                              // entity/projectiles/wind_charge (64x32): the wind charge's spinning swirl, translucent
    ItemGhastSpawnEgg,
    ItemWitherSummon,                        // the soul sand and skulls that summon it (an isometric render)
    ItemGoatHorn,                            // goat horn
    Chicken,                                 // entity/chicken (64x32): a chicken jockey's mount
    // Leather armour on players with their own skin (entity/equipment): layers 1 (helmet, chestplate, boots)
    // and 2 (leggings), the base dyed in each team's colour (Quad::color picks red or blue) and the undyed overlay.
    ArmorLeather1, ArmorLeather1Overlay, ArmorLeather2, ArmorLeather2Overlay,
    Ladder,                                  // ladder
    Ice, CrimsonPlanks, WarpedPlanks, EndStone, Obsidian,  // blocks (ice is drawn opaque)
    Explosion0, Explosion1, Explosion2, Explosion3, Explosion4, Explosion5, Explosion6, Explosion7,  // particle/explosion_0..15
    Explosion8, Explosion9, Explosion10, Explosion11, Explosion12, Explosion13, Explosion14, Explosion15,
    Gust0, Gust1, Gust2, Gust3, Gust4, Gust5, Gust6, Gust7, Gust8, Gust9, Gust10, Gust11,  // particle/gust_0..11 (wind charge)
    CriticalHit,                             // particle/critical_hit
};

struct MeshVertex {
    float x, y, z;  // grid space
    float u, v;     // 0..1 within the texture (Minecraft's 0..16 / 16)
};

struct Quad {
    std::array<MeshVertex, 4> v;  // counter-clockwise seen from the front
    Texture texture;
    DyeColor color;   // wool only
    Direction face;   // for normals/lighting; rails use Up
    float shade;      // FaceBakery.getShade: up 1.0, down 0.5, N/S 0.8, E/W 0.6
    bool cutout;      // alpha-tested (BlockRenderLayer.CUTOUT): rails
    bool doubleSided; // rail models have up and down faces on one plane
    BlockPos block;
};

// FaceBakery.getShade
float faceShade(Direction d);

// Block.shouldRenderFace: hidden when the neighbour fully covers that face.
bool shouldRenderFace(const BlockGrid& grid, const BlockPos& pos, Direction face);

std::vector<Quad> buildSectionMesh(const BlockGrid& grid, const BlockPos& sectionPos);
// Quads for one block (used by buildSectionMesh, and for held-item/preview models).
void appendBlockQuads(const BlockGrid* grid, const BlockPos& pos, BlockState state, std::vector<Quad>& out);

}  // namespace steve
