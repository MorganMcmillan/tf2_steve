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

// ItemRenderer.renderGuiItemDecorations' cooldown (ender pearls, and Steve's rod, fire charges and
// spawn eggs): a translucent white box over the bottom of the 16x16 slot, as tall as the fraction of
// the cooldown that's left (1 just used .. 0 ready). Height 0 means nothing to draw.
struct CooldownRect {
    int x, y, w, h;
};
CooldownRect cooldownOverlay(int slotX, int slotY, float fractionLeft);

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
