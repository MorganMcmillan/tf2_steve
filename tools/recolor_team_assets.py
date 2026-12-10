#!/usr/bin/env python3
"""Make TF2 team recolors of Steve's skin, TNT, fire and the fire charge (Pillow only).

Steve's skin (and the zombie, who wears the same clothes) is already
BLU-coloured and TNT is already RED-coloured, so each gets only the other
team's version. Fire and the fire charge (the ghast
fireball weapon) are orange, so they get both.

Like extract_minecraft_assets.py, this reads the textures from the player's own
Minecraft jar; nothing from Mojang is shipped. Output goes to recolor_assets/
(listed as unshippable alongside the other extracted assets):

  recolor_assets/red/steve.png, fire_0.png, fire_1.png, fire_charge.png, zombie.png
  recolor_assets/blu/tnt_side.png, tnt_top.png, tnt_bottom.png, fire_0.png, fire_1.png, fire_charge.png
  recolor_assets/preview.png      side-by-side review sheet (original vs recolors)

Usage:  python tools/recolor_team_assets.py [--jar path/to/1.14.4.jar] [--out recolor_assets]
"""

from __future__ import annotations

import argparse
import colorsys
import io
import os
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

DEFAULT_JAR = Path(os.environ.get("APPDATA", "~")) / ".minecraft/versions/1.14.4/1.14.4.jar"

TEXTURES = {
    "steve": "assets/minecraft/textures/entity/steve.png",
    "tnt_side": "assets/minecraft/textures/block/tnt_side.png",
    "tnt_top": "assets/minecraft/textures/block/tnt_top.png",
    "tnt_bottom": "assets/minecraft/textures/block/tnt_bottom.png",
    "fire_0": "assets/minecraft/textures/block/fire_0.png",
    "fire_1": "assets/minecraft/textures/block/fire_1.png",
    "fire_charge": "assets/minecraft/textures/item/fire_charge.png",
    "zombie": "assets/minecraft/textures/entity/zombie/zombie.png",
    "ravager": "assets/minecraft/textures/entity/illager/ravager.png",
    "skeleton": "assets/minecraft/textures/entity/skeleton/skeleton.png",
    "wither_skeleton": "assets/minecraft/textures/entity/skeleton/wither_skeleton.png",
    "creeper": "assets/minecraft/textures/entity/creeper/creeper.png",
    "vindicator": "assets/minecraft/textures/entity/illager/vindicator.png",
    "chicken": "assets/minecraft/textures/entity/chicken.png",
    "enderman": "assets/minecraft/textures/entity/enderman/enderman.png",
    "magma_cube": "assets/minecraft/textures/entity/slime/magmacube.png",
    "piglin_brute": "assets/minecraft/textures/entity/piglin/piglin_brute.png",
    "ghast": "assets/minecraft/textures/entity/ghast/ghast.png",
    "ghast_shooting": "assets/minecraft/textures/entity/ghast/ghast_shooting.png",
    "wither": "assets/minecraft/textures/entity/wither/wither.png",
    "wither_invulnerable": "assets/minecraft/textures/entity/wither/wither_invulnerable.png",
    "wither_armor": "assets/minecraft/textures/entity/wither/wither_armor.png",
}


def recolor(img: Image.Image, mapper) -> Image.Image:
    """Apply mapper(x, y, h, s, v) -> (h, s, v) or None (keep) to every pixel. h in degrees."""
    img = img.convert("RGBA")
    out = img.copy()
    px, dst = img.load(), out.load()
    for y in range(img.height):
        for x in range(img.width):
            r, g, b, a = px[x, y]
            h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
            res = mapper(x, y, h * 360, s, v)
            if res is None:
                continue
            h2, s2, v2 = res
            r2, g2, b2 = colorsys.hsv_to_rgb((h2 % 360) / 360, min(max(s2, 0), 1), min(max(v2, 0), 1))
            dst[x, y] = (round(r2 * 255), round(g2 * 255), round(b2 * 255), a)
    return out


# --- Steve: BLU -> RED --------------------------------------------------------
# Shirt is cyan (~180 deg) and trousers indigo (~249 deg). Both go red; the
# trousers become a darker brick red so the two garments stay distinct.
# The head is left alone (eyes are indigo, the face is skin) -- head UVs are
# x 0-63, y 0-15 on the 64x64 skin (head + hat layer).
def steve_red(x, y, h, s, v):
    if y < 16 or s < 0.3 or not (165 <= h <= 285):
        return None
    if h >= 215:  # trousers: dark brick red (a straight hue map lands on pink)
        return (4, 0.75, v * 0.78)
    return (-(h - 180) * 0.3, s * 0.95, v * 0.98)


# --- Mobs (Steve's spawn eggs) -----------------------------------------------
# The zombie wears Steve's clothes: a cyan shirt (~180 deg) and indigo trousers
# (~240 deg) over green skin (~90-105 deg). Like Steve, BLU is the stock texture
# and RED moves the clothes to red and brick red; the skin isn't in the hue band.
def zombie_red(x, y, h, s, v):
    if s < 0.3 or not (165 <= h <= 285):
        return None
    if h >= 215:  # trousers
        return (4, 0.75, v * 0.78)
    return (-(h - 180) * 0.3, s * 0.95, v * 0.98)


# The ravager's metal trim (bands, rings, the saddle's chains) is a pale grey-teal
# (~175-185 deg, saturation 0.15-0.4) on a brown-grey hide. Both teams move the
# trim and roughly double its saturation so it reads as a team colour: RED to
# red, BLU to TF2's blue. The hide, the orange saddle and the eyes are left alone.
def ravager_red(x, y, h, s, v):
    if s < 0.1 or not (150 <= h <= 210):
        return None
    return (2, min(1.0, s * 2.2 + 0.1), v * 0.95)


def ravager_blu(x, y, h, s, v):
    if s < 0.1 or not (150 <= h <= 210):
        return None
    return (207, min(1.0, s * 2.0 + 0.1), v)


# Skeletons are bare bone with no colour of their own, so each team tints the
# bones: a pale wash on the skeleton (stronger on the light bone than in the
# dark sockets), a deeper one on the near-black wither skeleton.
def skeleton_red(x, y, h, s, v):
    return (2, 0.28 * v, v)


def skeleton_blu(x, y, h, s, v):
    return (207, 0.32 * v, v)


def wither_skeleton_red(x, y, h, s, v):
    return None if v < 0.06 else (2, 0.6, min(1.0, v * 1.25))


def wither_skeleton_blu(x, y, h, s, v):
    return None if v < 0.06 else (212, 0.55, min(1.0, v * 1.3))


# The creeper is all green (~70-160 deg); both teams move the green to their
# colour, keeping its mottling. The black face isn't saturated and stays.
def creeper_red(x, y, h, s, v):
    if s < 0.2 or not (60 <= h <= 170):
        return None
    return (2 + (h - 115) * 0.25, s, v * 0.95)


def creeper_blu(x, y, h, s, v):
    if s < 0.2 or not (60 <= h <= 170):
        return None
    return (207 + (h - 115) * 0.25, s, v)


# The vindicator wears teal trousers (~185 deg) and a red-brown coat (the body
# box, u 16-44, v 20-38). RED moves the trousers to red; BLU moves them to TF2's
# blue and the coat to a dark blue. The robe, arms and grey skin stay.
def _vindicator_coat(x, y, h, s):
    return 16 <= x < 44 and 20 <= y < 38 and s > 0.15 and (h <= 40 or h >= 320)


def vindicator_red(x, y, h, s, v):
    if y >= 20 and s > 0.15 and 150 <= h <= 215:  # not the head (its eyes are teal too)
        return (2, min(1.0, s * 1.3), v)
    return None


def vindicator_blu(x, y, h, s, v):
    if y >= 20 and s > 0.15 and 150 <= h <= 215:
        return (207, min(1.0, s * 1.3), v)
    if _vindicator_coat(x, y, h, s):
        return (218, s, v)
    return None


# The enderman is black with purple eyes (the extractor bakes the eyes layer in): the eyes take the team's colour.
def enderman_red(x, y, h, s, v):
    return (2, s, v) if s > 0.3 else None


def enderman_blu(x, y, h, s, v):
    return (207, s, v) if s > 0.3 else None


# The magma cube is already red and orange: RED keeps it, BLU turns its glow to cold blue.
def magma_cube_red(x, y, h, s, v):
    return None


def magma_cube_blu(x, y, h, s, v):
    return (207 + (h % 60) * 0.2, s, v) if s > 0.2 else None


# The brute's skin and gold stay; its near-black armour (legs, shoulders, loincloth) turns the team's colour.
def piglin_brute_red(x, y, h, s, v):
    return (2, 0.6, v * 1.6) if v < 0.3 and s < 0.35 else None


def piglin_brute_blu(x, y, h, s, v):
    return (207, 0.6, v * 1.6) if v < 0.3 and s < 0.35 else None


# The ghast is white like bone: a pale team wash (its dark eyes and mouth barely
# change). The wither is near-black like the wither skeleton, and its spawning
# texture a pale blue-white, so both get the wither skeleton's deeper tint and
# a light wash respectively. Its shield is a blue swirl: RED turns it red.
def ghast_red(x, y, h, s, v):
    return (2, 0.3 * v, v)


def ghast_blu(x, y, h, s, v):
    return (207, 0.34 * v, v)


ghast_shooting_red, ghast_shooting_blu = ghast_red, ghast_blu


# The chicken is grey-white feathers with a pure red comb and wattle and a brown beak and feet. Both
# teams wash the feathers like the ghast; BLU turns the comb blue too (RED's is already red).
def chicken_red(x, y, h, s, v):
    return (2, 0.3 * v, v) if s < 0.15 else None


def chicken_blu(x, y, h, s, v):
    if s < 0.15:
        return (207, 0.34 * v, v)
    return (207, s, v) if s > 0.8 and (h <= 20 or h >= 340) else None
wither_red, wither_blu = wither_skeleton_red, wither_skeleton_blu


def wither_invulnerable_red(x, y, h, s, v):
    return (2, 0.35 * v, v)


def wither_invulnerable_blu(x, y, h, s, v):
    return None  # already blue-white


def wither_armor_red(x, y, h, s, v):
    return None if s < 0.05 else (2, s, v)


def wither_armor_blu(x, y, h, s, v):
    return None


# --- TNT: RED -> BLU ----------------------------------------------------------
# Only the saturated red/orange pixels move; the grey sticks, white label and
# dark navy "TNT" lettering are not red and stay as they are.
def tnt_blu(x, y, h, s, v):
    if s < 0.45 or not (h >= 340 or h <= 30):
        return None
    return (h + 205, s * 0.85, v * 0.95)


# --- Fire: orange -> RED / BLU -----------------------------------------------
# Orange flame body is hue-shifted; the white-hot core is tinted toward the team.
def fire_red(x, y, h, s, v):
    if s < 0.15:
        return (355, 0.22, v)  # white core -> warm pink-white
    return (h - 24, min(s * 1.05, 1), v)


def fire_blu(x, y, h, s, v):
    if s < 0.15:
        return (205, 0.22, v)  # white core -> cool blue-white
    return (h + 190, s, v)


# --- Fire charge: orange -> RED / BLU -----------------------------------------
# A dark coal ball with glowing embers. The saturated embers (orange to yellow,
# hue ~20-41) take the team hue; the warm brown crust is tinted more gently; the
# dark grey coal is left alone so the ball still reads as a fire charge.
def _fire_charge(target_hue, spread):
    def mapper(x, y, h, s, v):
        if s >= 0.6:  # embers: keep the orange->yellow ramp as a ramp within the team hue
            return (target_hue + (h - 30) * spread, min(s * 1.05, 1), min(v * 1.05, 1))
        if s >= 0.35 and 10 <= h <= 55:  # warm brown crust
            return (target_hue, s * 0.7, v)
        return None
    return mapper


fire_charge_red = _fire_charge(0, 0.35)    # deep red embers, a little orange in the brightest
fire_charge_blu = _fire_charge(215, 0.6)   # blue embers, cyan-ish highlights


def read_textures(jar: Path) -> dict[str, Image.Image]:
    with zipfile.ZipFile(jar) as z:
        names = set(z.namelist())  # textures newer than the jar (the piglin brute is 1.16) are skipped
        return {k: Image.open(io.BytesIO(z.read(p))).convert("RGBA") for k, p in TEXTURES.items() if p in names}


def build_preview(sheets: list[tuple[str, list[Image.Image]]], path: Path, scale: int = 8) -> None:
    """One row per asset: label, then original followed by recolors, nearest-neighbour scaled."""
    pad, label_w = 12, 150
    rows = []
    for label, imgs in sheets:
        rows.append((label, [i.resize((i.width * scale, i.height * scale), Image.NEAREST) for i in imgs]))
    width = label_w + max(sum(i.width + pad for i in imgs) for _, imgs in rows) + pad
    height = sum(max(i.height for i in imgs) + pad for _, imgs in rows) + pad
    sheet = Image.new("RGBA", (width, height), (70, 70, 74, 255))
    d = ImageDraw.Draw(sheet)
    y = pad
    for label, imgs in rows:
        d.text((pad, y), label, fill=(255, 255, 255, 255))
        x = label_w
        for i in imgs:
            sheet.alpha_composite(i, (x, y))
            x += i.width + pad
        y += max(i.height for i in imgs) + pad
    sheet.convert("RGB").save(path)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--jar", type=Path, default=DEFAULT_JAR)
    ap.add_argument("--out", type=Path, default=Path("recolor_assets"))
    args = ap.parse_args()

    tex = read_textures(args.jar.expanduser())
    red, blu = args.out / "red", args.out / "blu"
    red.mkdir(parents=True, exist_ok=True)
    blu.mkdir(parents=True, exist_ok=True)

    results = {"steve_red": recolor(tex["steve"], steve_red)}
    for n in ("tnt_side", "tnt_top", "tnt_bottom"):
        results[f"{n}_blu"] = recolor(tex[n], tnt_blu)
    for n in ("fire_0", "fire_1"):
        results[f"{n}_red"] = recolor(tex[n], fire_red)
        results[f"{n}_blu"] = recolor(tex[n], fire_blu)
    results["fire_charge_red"] = recolor(tex["fire_charge"], fire_charge_red)
    results["fire_charge_blu"] = recolor(tex["fire_charge"], fire_charge_blu)
    results["zombie_red"] = recolor(tex["zombie"], zombie_red)
    results["ravager_red"] = recolor(tex["ravager"], ravager_red)
    results["ravager_blu"] = recolor(tex["ravager"], ravager_blu)
    for mob in ("skeleton", "wither_skeleton", "creeper", "vindicator", "ghast", "ghast_shooting", "wither",
                "wither_invulnerable", "wither_armor", "chicken", "enderman", "magma_cube", "piglin_brute"):
        if mob not in tex:
            continue
        results[f"{mob}_red"] = recolor(tex[mob], globals()[f"{mob}_red"])
        results[f"{mob}_blu"] = recolor(tex[mob], globals()[f"{mob}_blu"])

    for name, img in results.items():
        base, team = name.rsplit("_", 1)
        img.save((red if team == "red" else blu) / f"{base}.png")

    def frames(img, idx=(0, 8, 16, 24)):  # 16x16 frames from the animation strip
        return [img.crop((0, i * 16, 16, i * 16 + 16)) for i in idx]

    sheets = [
        ("Steve  BLU(orig) | RED", [tex["steve"], results["steve_red"]]),
        ("TNT side  RED(orig) | BLU", [tex["tnt_side"], results["tnt_side_blu"]]),
        ("TNT top  RED(orig) | BLU", [tex["tnt_top"], results["tnt_top_blu"]]),
        ("TNT bottom  RED(orig) | BLU", [tex["tnt_bottom"], results["tnt_bottom_blu"]]),
    ]
    for n in ("fire_0", "fire_1"):
        sheets.append((f"{n} orig", frames(tex[n])))
        sheets.append((f"{n} RED", frames(results[f"{n}_red"])))
        sheets.append((f"{n} BLU", frames(results[f"{n}_blu"])))
    sheets.append(("fire charge  orig | RED | BLU",
                   [tex["fire_charge"], results["fire_charge_red"], results["fire_charge_blu"]]))
    sheets.append(("zombie  BLU(orig) | RED", [tex["zombie"], results["zombie_red"]]))
    sheets.append(("ravager  orig | RED | BLU", [tex["ravager"], results["ravager_red"], results["ravager_blu"]]))
    for mob in ("skeleton", "wither_skeleton", "creeper", "vindicator", "ghast", "ghast_shooting", "wither",
                "wither_invulnerable", "wither_armor", "chicken", "enderman", "magma_cube", "piglin_brute"):
        if mob not in tex:
            continue
        sheets.append((f"{mob}  orig | RED | BLU", [tex[mob], results[f"{mob}_red"], results[f"{mob}_blu"]]))
    build_preview(sheets, args.out / "preview.png")
    print(f"wrote {len(results)} textures and preview.png to {args.out}")


if __name__ == "__main__":
    main()
