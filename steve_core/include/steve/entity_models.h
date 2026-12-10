// Client-side models for things that are not grid blocks, ported from:
//   fire       - blockstates/fire.json multipart + block/fire_floor, fire_side,
//                fire_side_alt, fire_up models, baked like FaceBakery
//   primed TNT - TNTRenderer (pulse before exploding, white flash)
//   minecart   - MinecartModel cuboids + RendererModel transforms +
//                MinecartRenderer pose (follows the track's slope)
// All output is Quads in grid space, like meshing.h.
#pragma once

#include <string>
#include <vector>

#include "steve/block_grid.h"
#include "steve/meshing.h"

namespace steve {

// --- Block model elements (BlockPart / FaceBakery) ---
struct ModelFace {
    Direction dir;
    float uv[4];      // u0, v0, u1, v1 in pixels (0..16)
    int rotation;     // 0, 90, 180, 270
    Texture texture;
};
struct ModelElement {
    float from[3], to[3];  // pixels
    bool rotated = false;
    float origin[3] = {8, 8, 8};
    Axis axis = Axis::Y;
    float angle = 0;       // degrees: -45, -22.5, 0, 22.5, 45
    bool rescale = false;
    std::vector<ModelFace> faces;
};
// Bake elements into quads at `pos`, after a blockstate "y" rotation.
void bakeElements(const std::vector<ModelElement>& elements, const BlockPos& pos, int yRotation, bool shade,
                  std::vector<Quad>& out);

// --- Fire ---
// FireBlock.getStateForPlacement + blockstates/fire.json: the floor model when
// it stands on something solid (or nothing beside it burns), otherwise the
// side/up models facing the flammable neighbours.
// `attach`: Direction (as int) of the surface a flint-and-steel fire clings to, or -1.
void appendFireQuads(const BlockGrid& grid, const BlockPos& pos, bool solidFloorBelow, std::vector<Quad>& out,
                     int attach = -1);

// --- Primed TNT (TNTRenderer) ---
struct PrimedTntLook {
    float scale;       // 1 .. 1.3 swelling in the last 10 ticks
    float flashAlpha;  // white overlay alpha; 0 when not flashing this tick
};
PrimedTntLook primedTntLook(int fuse, float partialTick);
// TNT cube centred on (x, z), bottom at y, scaled about its centre.
// blue: BLU's TNT texture.
void appendPrimedTntQuads(const Vec3d& pos, float scale, std::vector<Quad>& out, bool blue = false);

// --- Minecart (MinecartRenderer + MinecartModel) ---
struct MinecartPose {
    Vec3d position;  // model origin
    float yaw;       // degrees, MinecartRenderer's p_76986_8_
    float pitch;     // degrees, tilt along slopes
};
// Snap to the track and tilt along it like MinecartRenderer.render.
MinecartPose minecartPose(const BlockGrid& grid, const Vec3d& pos, float yaw, float pitch);
void appendMinecartQuads(const MinecartPose& pose, std::vector<Quad>& out);

// --- First-person right arm (FirstPersonRenderer.renderArmFirstPerson + PlayerRenderer.renderRightArm) ---
// Quads in view space, in Minecraft units (blocks): +x right, +y up, -z forward, the eye at the origin.
// swingProgress is 0..1 through a swing; equipProgress is 0 when fully raised.
// slim: a 3 pixel wide arm, for "slim" account skins.
void appendFirstPersonArmQuads(float swingProgress, float equipProgress, std::vector<Quad>& out, bool slim = false);

// --- Held item in first person (FirstPersonRenderer.renderItemInFirstPerson + the item's display transform) ---
// RailUp / RailDown are rails that extend a run one block up or down (placement.h RailSlope).
// Later items are added at the end: the HUD sizes its icon table from the last one (hud_steve.cpp).
enum class HeldItem { Wool, Rail, Tnt, FlintAndSteel, Minecart, Sword, Bow, Crossbow, RailUp, RailDown, EnderPearl, FireCharge,
                      SpawnEggZombie, SpawnEggRavager, SpawnEggSkeleton, SpawnEggWitherSkeleton, SpawnEggCreeper,
                      SpawnEggVindicator, SpawnEggGhast, WitherSummon, GoatHorn, Ladder, DiamondAxe, DiamondPickaxe, NetheriteHoe,
                      Ice, Planks, EndStone, Obsidian,     // the blocks Steve can choose in the building slot (Wool is the stock one)
                      Mace, WindCharge,
                      SpawnEggChicken,    // the Spawn Egg Chicken: a 3D chicken, held like a block
                      SpawnEggEnderman, SpawnEggMagmaCube, SpawnEggPiglinBrute };
constexpr int kHeldItemCount = static_cast<int>(HeldItem::SpawnEggPiglinBrute) + 1;
// The sword and the alternate melee tools: all swing with the sword's rules (weapons.h MeleeTool) and are held like it.
inline bool isMeleeHeld(HeldItem i) { return i == HeldItem::Sword || i == HeldItem::DiamondAxe || i == HeldItem::DiamondPickaxe || i == HeldItem::NetheriteHoe || i == HeldItem::Mace; }
struct HeldPose {
    float swingProgress = 0;  // 0..1 through a swing
    float equipProgress = 0;  // 0 raised .. 1 lowered
    float drawTicks = -1;     // ticks the bow / crossbow has been drawn; < 0 when not drawing
    bool crossbowLoaded = false;  // CrossbowItem.isCharged: the arrow sprite, held aimed
};
// Opaque-pixel mask of a held sprite ("sword", "bow", "bow_pulling_0", ..., "rail"): rows from the top,
// one byte per pixel (non-zero = opaque). With a mask the sprite is extruded into a thin slab with
// a side quad on every opaque edge, like ItemModelGenerator; without one only its two faces are drawn.
void setSpriteMask(const std::string& name, int width, int height, const std::vector<unsigned char>& opaque);
// A held item as the third-person right hand shows it (HeldItemLayer.renderArmWithItem + the item model's
// thirdperson_righthand display), in the hand's space: blocks, before the arm's own transform
// (BipedModel.translateToHand). Callers place it with the arm's rotation and pivot, like mobs.h's weapons do.
void appendThirdPersonItemQuads(HeldItem item, DyeColor teamColor, std::vector<Quad>& out, float drawTicks = -1.0f,
                                bool crossbowLoaded = false);
// The crossbow model's sprite (crossbow.json overrides): pulling_0/1/2 by charge while drawn (drawTicks >= 0),
// crossbow_arrow when loaded, otherwise crossbow_standby. The hotbar icon uses it too.
Texture crossbowTexture(float drawTicks, bool loaded);
// The bow model's sprite (bow.json overrides on BowItem's "pull", ticks / 20, sped up like Steve's draw):
// pulling_0, then pulling_1 at 0.65 and pulling_2 at 0.9 while drawn (drawTicks >= 0), otherwise the bow.
Texture bowTexture(float drawTicks);
// View space like appendFirstPersonArmQuads. Bows and crossbows switch to their pulling sprites and
// take the "using item" pose while drawing.
void appendHeldItemQuads(HeldItem item, DyeColor teamColor, const HeldPose& pose, std::vector<Quad>& out);
// A generated item model (the sprite as a thin slab, extruded with its mask) in 0..1 model space, for
// callers that place it themselves (mobs.h's held weapons).
void appendItemSpriteQuads(Texture texture, std::vector<Quad>& out);

// --- Arrow (ArrowRenderer) ---
// yaw is Minecraft's arrow yaw (atan2(x, z) of its motion, degrees) and pitch is atan2(y, horizontal)
// (positive = rising). `pos` is the arrow's centre.
void appendArrowQuads(const Vec3d& pos, float yawDeg, float pitchDeg, std::vector<Quad>& out);

// --- Thrown items (SpriteRenderer: ender pearls, fireballs) ---
// A camera-facing square of side `size` blocks centred on `pos`. `right` and `up` are the camera's
// unit axes in grid space.
void appendBillboardQuads(const Vec3d& pos, float size, Texture texture, const Vec3d& right, const Vec3d& up,
                          std::vector<Quad>& out);
// The fire charge sprite for a team colour (red unless the team colour is blue).
inline Texture fireChargeTexture(DyeColor teamColor) {
    return teamColor == DyeColor::Blue ? Texture::ItemFireChargeBlu : Texture::ItemFireChargeRed;
}

// --- Player (PlayerRenderer + PlayerModel / BipedModel, classic or slim arms) ---
struct PlayerPose {
    Vec3d position;        // feet, grid space
    float bodyYaw;         // degrees, Minecraft yaw (0 = south, +Z)
    float headYaw;         // head yaw relative to the body, degrees (netHeadYaw)
    float headPitch;       // degrees, positive looks down
    float limbSwing;       // walk cycle position
    float limbSwingAmount; // 0 (standing) .. 1 (full walk)
    float ageInTicks;      // drives the idle arm sway
    bool sneaking = false; // BipedModel.isSneak: the vanilla crouching pose
    bool swimming = false; // Pose.SWIMMING: body flat along the pitch, crawl arms, flutter kick (overrides sneaking)
    bool riding = false;   // BipedModel.isSitting: seated in a minecart, legs out in front and no walk cycle
    float swingProgress = 0.0f;  // 0..1 through an arm swing (BipedModel.swingProgress), 0 when not swinging
    // Ticks since death (LivingEntity.deathTime plus the partial tick), or < 0 while alive. LivingRenderer
    // topples the body about its feet over 20 ticks: sqrt((t - 1) / 20 * 1.6) of 90 degrees.
    float deathTicks = -1.0f;
    // The item in the right hand: the arm takes BipedModel's ITEM pose and the item is drawn in it.
    bool holdsItem = false;
    HeldItem heldItem = HeldItem::Sword;
    DyeColor teamColor = DyeColor::Red;
    // CrossbowItem.isCharged on the held crossbow: the loaded sprite, and BipedModel's CROSSBOW_HOLD arm pose.
    bool crossbowLoaded = false;
    // Ticks the held bow has been drawn or crossbow charging (< 0 when not): the pulling sprites and the
    // BOW_AND_ARROW / CROSSBOW_CHARGE arm poses.
    float drawTicks = -1.0f;
    // A player's own skin (see Texture::Steve, which the client points at it): its slim (Alex) 3px arms, its
    // second layer (hat, jacket, sleeves, pants) and the leather armour dyed in teamColor that marks the team.
    bool slimArms = false;
    bool skinOverlay = false;
    bool leatherArmor = false;
};
// The six body cuboids, plus the second skin layer and the leather armour if asked, posed like
// BipedModel.setRotationAngles and placed like LivingRenderer.render.
void appendPlayerQuads(const PlayerPose& pose, std::vector<Quad>& out);

}  // namespace steve
