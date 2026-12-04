#include "steve/hud.h"

#include <algorithm>
#include <cmath>

#include "steve/java_random.h"

namespace steve {
namespace hud {

HotbarLayout layoutHotbar(int screenWidth, int screenHeight, int selectedSlot) {
    HotbarLayout out;
    const int i = screenWidth / 2;
    out.barX = i - 91;
    out.barY = screenHeight - 22;
    out.selectorX = i - 91 - 1 + selectedSlot * 20;
    out.selectorY = screenHeight - 22 - 1;
    for (int s = 0; s < 9; ++s) out.slots[s] = HotbarSlot{i - 90 + s * 20 + 2, screenHeight - 16 - 3, -1};
    return out;
}

ExpBarLayout layoutExpBar(int w, int h, int tw) {
    return ExpBarLayout{w / 2 - 91, h - 32 + 3, (w - tw) / 2, h - 31 - 4};
}

int textWidth(const char* s, const unsigned char advances[256]) {
    int sum = 0;
    for (; *s; ++s) sum += advances[static_cast<unsigned char>(*s)];
    return sum;
}

ItemNameLayout layoutItemName(int w, int h, int tw) { return ItemNameLayout{(w - tw) / 2, h - 59}; }

int itemNameAlpha(int t) {
    if (t < 0) t = 0;
    if (t >= 40) return 0;
    return std::min(255, (40 - t) * 256 / 10);
}

float swordStrength(float fractionLeft) {
    const float f = std::min(1.0f, std::max(0.0f, fractionLeft));
    return (kSwordRechargeTicks * (1.0f - f) + 0.5f) / (kSwordRechargeTicks + 0.5f);
}

AttackIndicator layoutAttackIndicator(int w, int h, float fractionLeft, bool targetInReach, bool airborne) {
    AttackIndicator out;
    const float strength = swordStrength(fractionLeft);
    out.x = w / 2 - 8;
    out.y = h / 2 - 7 + 16;
    if (strength >= 1.0f) {
        if (targetInReach) {
            out.kind = AttackIndicator::Kind::Ready;
            out.crit = airborne;
        }
    } else {
        out.kind = AttackIndicator::Kind::Charging;
        out.fill = static_cast<int>(strength * 17.0f);
    }
    return out;
}

MinecraftHealth fromTf2Health(int hp, int maxHp) {
    MinecraftHealth out{0, 20.0f, 0.0f};
    if (maxHp <= 0) return out;
    const double scale = 20.0 / maxHp;
    out.health = static_cast<int>(std::ceil(std::min(hp, maxHp) * scale));
    if (hp > 0 && out.health == 0) out.health = 1;
    if (hp > maxHp) out.absorption = static_cast<float>(std::ceil((hp - maxHp) * scale));
    return out;
}

std::vector<HeartIcon> layoutHealth(int width, int height, const HealthState& st) {
    std::vector<HeartIcon> icons;
    const int health = st.current.health;
    const float healthMax = st.current.maxHealth;
    const float absorb = std::ceil(st.current.absorption);
    const int healthRows = static_cast<int>(std::ceil((healthMax + absorb) / 2.0f / 10.0f));
    const int rowHeight = std::max(10 - (healthRows - 2), 3);
    JavaRandom random(static_cast<int64_t>(st.tickCount) * 312871);
    const int left = width / 2 - 91;
    const int top = height - 39;  // left_height starts at 39
    const int kTop = 0;           // not hardcore
    const int background = st.highlight ? 25 : 16;
    const int margin = 16;        // no poison/wither

    float absorbRemaining = absorb;
    for (int i = static_cast<int>(std::ceil((healthMax + absorb) / 2.0f)) - 1; i >= 0; --i) {
        const int row = static_cast<int>(std::ceil(static_cast<float>(i + 1) / 10.0f)) - 1;
        const int x = left + i % 10 * 8;
        int y = top - row * rowHeight;
        if (health <= 4) y += random.nextInt(2);

        icons.push_back({x, y, HeartSprite::Container, background, kTop});
        if (st.highlight) {
            if (i * 2 + 1 < st.displayHealth) icons.push_back({x, y, HeartSprite::HighlightFull, margin + 54, kTop});
            else if (i * 2 + 1 == st.displayHealth) icons.push_back({x, y, HeartSprite::HighlightHalf, margin + 63, kTop});
        }
        if (absorbRemaining > 0.0f) {
            if (absorbRemaining == absorb && std::fmod(absorb, 2.0f) == 1.0f) {
                icons.push_back({x, y, HeartSprite::AbsorbHalf, margin + 153, kTop});
                absorbRemaining -= 1.0f;
            } else {
                icons.push_back({x, y, HeartSprite::AbsorbFull, margin + 144, kTop});
                absorbRemaining -= 2.0f;
            }
        } else if (i * 2 + 1 < health) {
            icons.push_back({x, y, HeartSprite::Full, margin + 36, kTop});
        } else if (i * 2 + 1 == health) {
            icons.push_back({x, y, HeartSprite::Half, margin + 45, kTop});
        }
    }
    return icons;
}

CooldownRect cooldownOverlay(int slotX, int slotY, float fractionLeft) {
    if (!(fractionLeft > 0.0f)) return {slotX, slotY + 16, 16, 0};
    if (fractionLeft > 1.0f) fractionLeft = 1.0f;
    // fillRect(x, y + floor(16 * (1 - f)), 16, ceil(16 * f), white, alpha 127)
    const int top = static_cast<int>(std::floor(16.0f * (1.0f - fractionLeft)));
    const int height = static_cast<int>(std::ceil(16.0f * fractionLeft));
    return {slotX, slotY + top, 16, height};
}

}  // namespace hud
}  // namespace steve
