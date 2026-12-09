// HUD layout from IngameGui.renderHotbar and ForgeIngameGui.renderHealth
// (1.14.4). Produces sprite placements in Minecraft GUI pixels
// (screen size / GUI scale); the engine draws them with VGUI.
#pragma once

#include <array>
#include <vector>

#include "steve/block_state.h"

namespace steve {
namespace hud {

// --- Hotbar ---
struct HotbarSlot {
    int x, y;    // top-left of the 16x16 item icon
    int count;   // number shown in the corner; -1 = no number
};
struct HotbarLayout {
    int barX, barY;            // widgets.png (0,0) 182x22
    int selectorX, selectorY;  // widgets.png (0,22) 24x22
    std::array<HotbarSlot, 9> slots;
};
HotbarLayout layoutHotbar(int screenWidth, int screenHeight, int selectedSlot);

// Steve's item counts: metal divided by the item's cost (design doc).
inline int itemCountForMetal(int metal, int cost) { return cost > 0 && metal > 0 ? metal / cost : 0; }

// ItemRenderer.renderGuiItemDecorations' cooldown (ender pearls, and Steve's fire charges and
// spawn eggs): a translucent white box over the bottom of the 16x16 slot, as tall as the fraction of
// the cooldown that's left (1 just used .. 0 ready). Height 0 means nothing to draw.
struct CooldownRect {
    int x, y, w, h;
};
CooldownRect cooldownOverlay(int slotX, int slotY, float fractionLeft);

// --- Experience bar and selected-item name (IngameGui.renderExpBar, renderSelectedItemName) ---
struct ExpBarLayout {
    int barX, barY;      // icons.png (0, 64) 182x5
    int levelX, levelY;  // the level number, drawn with four black outlines then 0x80FF20
};
ExpBarLayout layoutExpBar(int screenWidth, int screenHeight, int textWidth);
// Font.width: the sum of glyph advances (font/ascii.png, scripts/steve_font_widths.txt). Bytes only.
int textWidth(const char* s, const unsigned char advances[256]);
// The item name's top-left (centred, 59 above the bottom) and its alpha, `ticksSinceChange` ticks after the
// held item changed: opaque for 30 ticks, then fading out by tick 40 (toolHighlightTimer * 256 / 10).
struct ItemNameLayout { int x, y; };
ItemNameLayout layoutItemName(int screenWidth, int screenHeight, int textWidth);
int itemNameAlpha(int ticksSinceChange);

// --- Attack indicator (IngameGui.renderCrosshair, attackIndicator = crosshair) for Steve's sword ---
// The sword recharges in kSwordRechargeTicks; the server publishes the time left as the sword slot's cooldown
// (fraction left, 1 just swung .. 0 ready). A swing hits as a full crit when charged and Steve is airborne
// (isMeleeJumpCrit), so the ready icon marks that case.
constexpr float kSwordRechargeTicks = 12.0f;  // attackStrengthScale reaches 1 after 12 ticks (12.5 with its +0.5)
// PlayerEntity.getAttackStrengthScale for that fraction.
// rechargeTicks: the held tool's (meleeRechargeTicks); the sword's by default.
float swordStrength(float fractionLeft, float rechargeTicks = kSwordRechargeTicks);
struct AttackIndicator {
    enum class Kind { None, Charging, Ready } kind = Kind::None;
    int x = 0, y = 0;    // top-left, 16 px wide, 16 below the crosshair's top
    int fill = 0;        // Charging: width of the filled part of the 16x4 bar (icons.png (52, 94))
    bool crit = false;   // Ready and airborne: the swing would be a crit
};
// Charging draws the bar (36, 94) and its fill; Ready (charged and a target in reach) draws the sword (68, 94).
AttackIndicator layoutAttackIndicator(int screenWidth, int screenHeight, float fractionLeft, bool targetInReach, bool canCrit,
                                      float rechargeTicks = kSwordRechargeTicks);
// Ticks a tool of this attack speed takes to recharge (12 for the sword's 1.6).
inline float meleeRechargeTicks(float attackSpeed) { return 20.0f / attackSpeed - 0.5f; }

// --- Health ---
// TF2 health mapped onto Minecraft's scale: max health is 20 half-hearts,
// overheal becomes absorption (golden) half-hearts.
struct MinecraftHealth {
    int health;       // ceil'd, 0..20
    float maxHealth;  // 20
    float absorption; // ceil'd overheal
};
MinecraftHealth fromTf2Health(int hp, int maxHp);

enum class HeartSprite : uint8_t {
    Container,           // icons.png (16 or 25 when blinking, 0)
    Full, Half,          // (52, 0) / (61, 0)
    HighlightFull, HighlightHalf,  // (70, 0) / (79, 0): health just lost
    AbsorbFull, AbsorbHalf,        // (160, 0) / (169, 0): golden
};
struct HeartIcon {
    int x, y;
    HeartSprite sprite;
    int u, v;  // icons.png source (9x9)
};

struct HealthState {
    MinecraftHealth current;
    int displayHealth;   // healthLast: the value being blinked away
    bool highlight;      // healthBlinkTime > tickCount && (blink - tick) / 3 % 2 == 1
    int tickCount;
};
// ForgeIngameGui.renderHealth with left_height = 39 (its starting value).
// Includes the low-health wobble (Random seeded with tickCount * 312871).
std::vector<HeartIcon> layoutHealth(int screenWidth, int screenHeight, const HealthState& state);

}  // namespace hud
}  // namespace steve
