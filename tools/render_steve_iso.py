#!/usr/bin/env python3
"""Render Steve's skin as an isometric figure facing down-left (Pillow + numpy).

Boxes for head, body, arms and legs are textured from a 64x64 skin and drawn with a
z-buffer, nearest-neighbour sampled so the pixels stay crisp. The camera sees the
top, Steve's front (lower-left face) and his left side (lower-right face).

  python tools/render_steve_iso.py --skin skin.png --out steve_iso.png [--scale 6]

Other tools import render_iso(skin, scale) and top_crop(render).
"""

from __future__ import annotations

import argparse
from pathlib import Path

import numpy as np
from PIL import Image

# World: X = Steve's left, Y = up, Z = his front. Camera sits at (+X, +Y, +Z).
_R = np.array([1, 0, -1]) / np.sqrt(2)          # screen right
_U = np.array([-1, 2, -1]) / np.sqrt(6)         # screen up
_V = np.array([1, 1, 1]) / np.sqrt(3)           # toward the camera (depth)

# (name, texture u, v, size w, h, d, centre x, y, z) -- Minecraft units, feet at y=0
# Overlay (second layer) parts are drawn inflated so they sit outside the base layer.
_PARTS = [
    ("leg_r", 0, 16, 4, 12, 4, -2, 6, 0, 0),
    ("leg_l", 16, 48, 4, 12, 4, 2, 6, 0, 0),
    ("body", 16, 16, 8, 12, 4, 0, 18, 0, 0),
    ("arm_r", 40, 16, 4, 12, 4, -6, 18, 0, 0),
    ("arm_l", 32, 48, 4, 12, 4, 6, 18, 0, 0),
    ("head", 0, 0, 8, 8, 8, 0, 28, 0, 0),
    ("leg_r2", 0, 32, 4, 12, 4, -2, 6, 0, 0.5),
    ("leg_l2", 0, 48, 4, 12, 4, 2, 6, 0, 0.5),
    ("body2", 16, 32, 8, 12, 4, 0, 18, 0, 0.5),
    ("arm_r2", 40, 32, 4, 12, 4, -6, 18, 0, 0.5),
    ("arm_l2", 48, 48, 4, 12, 4, 6, 18, 0, 0.5),
    ("head2", 32, 0, 8, 8, 8, 0, 28, 0, 0.5),
]
_SHADE = {"top": 1.0, "front": 0.86, "left": 0.7}


def _faces(u, v, w, h, d, cx, cy, cz, grow):
    """Yield (shade, texture box, origin, edge_a, edge_b, tex_a_len, tex_b_len).

    Edge vectors run along increasing texture x / y, in world units."""
    hw, hh, hd = w / 2 + grow, h / 2 + grow, d / 2 + grow
    c = np.array([cx, cy, cz], float)
    # front (+Z): texture x runs toward Steve's left (+X), y runs down
    yield "front", (u + d, v + d, w, h), c + [-hw, hh, hd], np.array([2 * hw, 0, 0]), np.array([0, -2 * hh, 0])
    # left side (+X): texture x runs toward the back (-Z), y runs down
    yield "left", (u + d + w, v + d, d, h), c + [hw, hh, hd], np.array([0, 0, -2 * hd]), np.array([0, -2 * hh, 0])
    # top (+Y): texture x runs +X, y runs toward the front (+Z)... top texture's y runs front-to-back
    yield "top", (u + d, v, w, d), c + [-hw, hh, -hd], np.array([2 * hw, 0, 0]), np.array([0, 0, 2 * hd])


def render_iso(skin: Image.Image, scale: int = 6) -> Image.Image:
    """Return an RGBA render, cropped to the figure. scale = output pixels per Minecraft unit."""
    skin = skin.convert("RGBA")
    tex = np.asarray(skin)
    if skin.height == 32:  # legacy 64x32 skins have no second layer or separate left limbs
        full = np.zeros((64, 64, 4), np.uint8)
        full[:32] = tex
        full[48:64, 16:32] = tex[16:32, 0:16][:, ::-1]
        full[48:64, 32:48] = tex[16:32, 40:56][:, ::-1]
        tex = full

    # Bounds of the figure on screen (units): take the projected extremes with a margin.
    pts = np.array([[x, y, z] for x in (-8, 8) for y in (0, 32 + 4) for z in (-4, 4)], float)
    sx, sy = pts @ _R, pts @ _U
    x0, y1 = sx.min() - 1, sy.max() + 1
    W = int(np.ceil((sx.max() + 1 - x0) * scale))
    H = int(np.ceil((y1 - (sy.min() - 1)) * scale))

    color = np.zeros((H, W, 4), np.uint8)
    zbuf = np.full((H, W), -np.inf)
    px, py = np.meshgrid(np.arange(W) + 0.5, np.arange(H) + 0.5)
    X = x0 + px / scale          # screen units
    Y = y1 - py / scale

    for name, u, v, w, h, d, cx, cy, cz, grow in _PARTS:
        for face, (tu, tv, tw, th), p0, ea, eb in _faces(u, v, w, h, d, cx, cy, cz, grow):
            # Screen-space basis of the face; solve (X,Y) = P0 + a*ea + b*eb.
            P0 = np.array([p0 @ _R, p0 @ _U])
            A = np.array([ea @ _R, ea @ _U])
            B = np.array([eb @ _R, eb @ _U])
            det = A[0] * B[1] - A[1] * B[0]
            dx, dy = X - P0[0], Y - P0[1]
            a = (dx * B[1] - dy * B[0]) / det
            b = (A[0] * dy - A[1] * dx) / det
            inside = (a >= 0) & (a < 1) & (b >= 0) & (b < 1)
            if not inside.any():
                continue
            depth = (p0 + a[..., None] * ea + b[..., None] * eb) @ _V
            ti = np.clip((a * tw).astype(int), 0, tw - 1) + tu
            tj = np.clip((b * th).astype(int), 0, th - 1) + tv
            texel = tex[tj, ti]
            win = inside & (depth > zbuf) & (texel[..., 3] > 0)
            if not win.any():
                continue
            shaded = texel.copy()
            shaded[..., :3] = (texel[..., :3] * _SHADE[face]).astype(np.uint8)
            color[win] = shaded[win]
            zbuf[win] = depth[win]

    img = Image.fromarray(color, "RGBA")
    return img.crop(img.getbbox())


def top_crop(render: Image.Image, fraction: float = 0.5) -> Image.Image:
    """Head and shoulders: the top `fraction` of the figure's height."""
    return render.crop((0, 0, render.width, round(render.height * fraction))).crop(
        render.crop((0, 0, render.width, round(render.height * fraction))).getbbox())


def fit(img: Image.Image, size: tuple[int, int], bottom: bool = False, fill: float = 0.9) -> Image.Image:
    """Scale (nearest) to fit a canvas, keeping aspect, centred (or bottom-aligned)."""
    s = min(size[0] * fill / img.width, size[1] * fill / img.height)
    # Prefer whole-number upscales so texels stay square; fall back to nearest at any ratio.
    if s >= 1:
        s = int(s)
    new = (max(1, round(img.width * s)), max(1, round(img.height * s)))
    scaled = img.resize(new, Image.NEAREST)
    canvas = Image.new("RGBA", size, (0, 0, 0, 0))
    y = size[1] - new[1] - round(size[1] * 0.04) if bottom else (size[1] - new[1]) // 2
    canvas.alpha_composite(scaled, ((size[0] - new[0]) // 2, y))
    return canvas


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--skin", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--scale", type=int, default=6)
    args = ap.parse_args()
    render_iso(Image.open(args.skin), args.scale).save(args.out)
    print(f"wrote {args.out}")


if __name__ == "__main__":
    main()
