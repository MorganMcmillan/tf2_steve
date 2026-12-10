#!/usr/bin/env python3
"""Extract the Minecraft assets the Steve class needs and convert them for Source.

Steve's code is ported, but his textures and sounds are Mojang's and are not
shipped with the mod. Each player runs this script against their own copy of
Minecraft:

  Local install (default): reads the client jar and sound files the Minecraft
  Launcher already downloaded.

      python extract_minecraft_assets.py [--out <mod folder>]   (default: source-sdk-2013/game/mod_tf)

  Microsoft account (--download): signs in with the device-code flow, checks
  that the account owns Minecraft (Minecraft Services entitlements), and only
  then downloads the client jar and sounds from Mojang, verifying every SHA-1.

      python extract_minecraft_assets.py --out <mod folder> --download --client-id <Azure app id>

  The Azure app must be a public client with the XboxLive.signin scope, and
  Mojang must have approved it for the Minecraft Services API
  (https://aka.ms/mce-reviewappid). The client id can also come from the
  STEVE_MSA_CLIENT_ID environment variable. Tokens are kept in memory only.

Output (inside --out, ready to merge into a Source mod folder):
  materials/steve/blocks/*.vtf|vmt   block textures (wool, TNT, rail, stone, fire) and the minecart skin
  materials/vgui/steve/*.vtf|vmt     HUD sheets (icons.png / widgets.png / bars.png layout of 1.14)
  materials/vgui/steve/items/*.vmt   hotbar item icons
  sound/steve/**/*.wav               sounds, converted from Ogg with ffmpeg
  scripts/game_sounds_steve.txt      soundscript: Steve.<minecraft.event.name>
  steve_assets_manifest.json         what was extracted, from which version

The default version is 26.3. Other
versions work too: 1.12 (legacy texture names), 1.13-1.20.1 (sheet HUD) and
1.20.2+ (sprite HUD, re-assembled into the 1.14 sheet layout). 1.21.5+ has a
finished texture for every spawn egg, including the Wither's; older versions get tinted eggs and a soul sand
and skulls icon for the Wither.

Requires Python 3.8+ and Pillow. Sounds need ffmpeg on PATH (or --no-sounds).
"""

from __future__ import annotations

import argparse
import hashlib
import io
import json
import os
import platform
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

try:
    from PIL import Image
except ImportError:  # pragma: no cover
    sys.exit("This script needs Pillow: python -m pip install Pillow")

DEFAULT_VERSION = "26.3"
USER_AGENT = "steve-asset-extractor/1.0"

# --------------------------------------------------------------------------
# What to extract

WOOL_COLORS = [  # DyeColor order, matching steve::DyeColor
    "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
    "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black",
]
# 1.12 used metadata colour names
LEGACY_WOOL = {"light_gray": "silver"}

# output name -> candidate paths inside the jar (modern first)
BLOCK_TEXTURES: dict[str, list[str]] = {
    **{
        f"{c}_wool": [f"textures/block/{c}_wool.png", f"textures/blocks/wool_colored_{LEGACY_WOOL.get(c, c)}.png"]
        for c in WOOL_COLORS
    },
    "tnt_side": ["textures/block/tnt_side.png", "textures/blocks/tnt_side.png"],
    "tnt_top": ["textures/block/tnt_top.png", "textures/blocks/tnt_top.png"],
    "tnt_bottom": ["textures/block/tnt_bottom.png", "textures/blocks/tnt_bottom.png"],
    "rail": ["textures/block/rail.png", "textures/blocks/rail_normal.png"],
    "rail_corner": ["textures/block/rail_corner.png", "textures/blocks/rail_normal_turned.png"],
    "ladder": ["textures/block/ladder.png", "textures/blocks/ladder.png"],
    "oak_planks": ["textures/block/oak_planks.png", "textures/blocks/planks_oak.png"],
    # The Crafter's other blocks. The nether planks are 1.16+; find_block recolors oak planks without them.
    "ice": ["textures/block/ice.png", "textures/blocks/ice.png"],
    "end_stone": ["textures/block/end_stone.png", "textures/blocks/end_stone.png"],
    "obsidian": ["textures/block/obsidian.png", "textures/blocks/obsidian.png"],
    "crimson_planks": ["textures/block/crimson_planks.png"],
    "warped_planks": ["textures/block/warped_planks.png"],
    "fire_0": ["textures/block/fire_0.png", "textures/blocks/fire_layer_0.png"],
    "fire_1": ["textures/block/fire_1.png", "textures/blocks/fire_layer_1.png"],
    "minecart": ["textures/entity/minecart.png", "textures/entity/minecart/minecart.png"],  # 64x32 MinecartModel skin (moved in 1.21.2)
    "steve": ["textures/entity/steve.png", "textures/entity/player/wide/steve.png"],  # moved in 1.21.2
    "arrow": ["textures/entity/projectiles/arrow.png", "textures/entity/arrow.png"],  # 32x32 ArrowRenderer texture  # 64x32 player skin (ModelBiped UV layout)
}
CUTOUT_TEXTURES = {"rail", "rail_corner", "ladder", "fire_0", "fire_1", "minecart", "steve", "arrow"}

# 1.20.2+ split icons.png / widgets.png into sprites. Re-assemble them at the
# 1.14 positions steve::hud uses: (sprite, x, y, w, h) on a 256x256 sheet.
ICONS_SPRITES = [
    ("hud/crosshair", 0, 0, 15, 15),
    ("hud/heart/container", 16, 0, 9, 9),
    ("hud/heart/container_blinking", 25, 0, 9, 9),
    ("hud/heart/full", 52, 0, 9, 9),
    ("hud/heart/half", 61, 0, 9, 9),
    ("hud/heart/full_blinking", 70, 0, 9, 9),
    ("hud/heart/half_blinking", 79, 0, 9, 9),
    ("hud/heart/absorbing_full", 160, 0, 9, 9),
    ("hud/heart/absorbing_half", 169, 0, 9, 9),
    ("hud/crosshair_attack_indicator_background", 36, 94, 16, 4),
    ("hud/crosshair_attack_indicator_progress", 52, 94, 16, 4),
    ("hud/crosshair_attack_indicator_full", 68, 94, 16, 16),
    ("hud/experience_bar_background", 0, 64, 182, 5),
    ("hud/experience_bar_progress", 0, 69, 182, 5),
]
WIDGETS_SPRITES = [
    ("hud/hotbar", 0, 0, 182, 22),
    ("hud/hotbar_selection", 0, 22, 24, 22),
]
# bars.png (BossOverlayGui): each BossInfo.Color's background at v = ordinal * 10, its fill 5 below.
BARS_SPRITES = [
    ("boss_bar/blue_background", 0, 10, 182, 5),
    ("boss_bar/blue_progress", 0, 15, 182, 5),
    ("boss_bar/red_background", 0, 20, 182, 5),
    ("boss_bar/red_progress", 0, 25, 182, 5),
]

# Block sounds are raised so their loudest sample reaches this level (dBFS); Source can't boost a sound past its volume.
BLOCK_SOUND_PEAK_DB = -1.0


def peak_normalize(ffmpeg: str, wav: Path, target_db: float) -> None:
    """Scale a wav in place so its peak sample sits at target_db. Two passes: measure, then apply the gain."""
    flags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    probe = subprocess.run([ffmpeg, "-hide_banner", "-i", str(wav), "-af", "volumedetect", "-f", "null", "-"],
                           capture_output=True, text=True, creationflags=flags)
    m = re.search(r"max_volume: (-?[\d.]+) dB", probe.stderr)
    if not m:
        return
    gain = target_db - float(m.group(1))
    if abs(gain) < 0.05:
        return
    tmp = wav.with_name(wav.stem + ".norm.wav")
    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", str(wav), "-af", f"volume={gain:.2f}dB",
                    "-sample_fmt", "s16", str(tmp)], check=True, creationflags=flags)
    tmp.replace(wav)


# Minecraft sound events Steve uses (steve::WorldEventType and weapons).
SOUND_EVENTS = [
    "block.wooden_pressure_plate.click_on",
    "block.wooden_pressure_plate.click_off",
    "entity.tnt.primed",
    "entity.generic.explode",
    "block.fire.ambient",
    "block.fire.extinguish",
    "item.flintandsteel.use",
    "block.wool.break",
    "block.wool.place",
    "block.wood.break",
    "block.wood.place",
    "block.glass.break",  # ice
    "block.glass.place",
    "block.stone.break",  # end stone and obsidian
    "block.stone.place",
    "block.metal.break",
    "block.metal.place",
    "block.ladder.break",
    "block.ladder.place",
    "block.grass.break",  # TNT is grass-type in Minecraft
    "block.grass.place",
    "entity.arrow.shoot",
    "entity.arrow.hit",
    "item.crossbow.shoot",
    "item.crossbow.loading_start",
    "item.crossbow.loading_middle",
    "item.crossbow.loading_end",
    "entity.minecart.riding",
    "entity.minecart.inside",
    "entity.player.attack.crit",
    "entity.player.attack.sweep",
    "entity.player.attack.strong",
    "entity.fishing_bobber.throw",
    "entity.fishing_bobber.retrieve",
    "entity.player.hurt",
    "entity.player.death",
    "entity.ender_pearl.throw",
    # The mace and wind charge (1.21+; older versions lack them and the items stay without icons or sounds).
    "item.mace.smash_air",
    "item.mace.smash_ground",
    "item.mace.smash_ground_heavy",
    "entity.wind_charge.throw",
    "entity.wind_charge.wind_burst",
    "entity.enderman.teleport",
    "entity.ghast.shoot",
    # The goat horn (SteveServer steve_horn): ponder, seek, admire and yearn, heard map-wide like Minecraft's 256 blocks.
    "item.goat_horn.sound.0",
    "item.goat_horn.sound.2",
    "item.goat_horn.sound.4",
    "item.goat_horn.sound.6",
    # Steve's mobs (spawn eggs; steve_mob_server.cpp plays Steve.entity.<mob>.<event>).
    "entity.zombie.ambient",
    "entity.zombie.hurt",
    "entity.zombie.death",
    "entity.zombie.step",
    "entity.ravager.ambient",
    "entity.ravager.hurt",
    "entity.ravager.death",
    "entity.ravager.step",
    "entity.ravager.attack",
    "entity.ravager.stunned",
    "entity.ravager.roar",
    "entity.skeleton.ambient",
    "entity.skeleton.hurt",
    "entity.skeleton.death",
    "entity.skeleton.step",
    "entity.skeleton.shoot",
    "entity.wither_skeleton.ambient",
    "entity.wither_skeleton.hurt",
    "entity.wither_skeleton.death",
    "entity.wither_skeleton.step",
    "entity.creeper.primed",
    "entity.creeper.hurt",
    "entity.creeper.death",
    "entity.vindicator.ambient",
    "entity.vindicator.hurt",
    "entity.vindicator.death",
    "entity.ghast.ambient",
    "entity.ghast.hurt",
    "entity.ghast.death",
    "entity.ghast.warn",
    "entity.wither.ambient",
    "entity.wither.hurt",
    "entity.wither.death",
    "entity.wither.shoot",
    "entity.wither.spawn",
    "entity.wither.break_block",
    "entity.chicken.ambient",
    "entity.chicken.hurt",
    "entity.chicken.death",
    "entity.chicken.step",
    "entity.enderman.ambient",
    "entity.enderman.hurt",
    "entity.enderman.death",
    "entity.enderman.scream",
    "entity.magma_cube.hurt",
    "entity.magma_cube.hurt_small",
    "entity.magma_cube.death",
    "entity.magma_cube.death_small",
    "entity.magma_cube.squish",
    "entity.magma_cube.squish_small",
    "entity.magma_cube.jump",
    "entity.piglin_brute.ambient",
    "entity.piglin_brute.hurt",
    "entity.piglin_brute.death",
    "entity.piglin_brute.step",
    "entity.piglin_brute.angry",
]

# Steve's mobs: entity texture and SpawnEggItem colours (Items.java). Each team's texture comes from
# tools/recolor_team_assets.py's <mob>_red / <mob>_blu mapper; with no BLU mapper the stock texture
# is BLU (zombies wear Steve's blue clothes).
MOBS = [
    ("zombie", "textures/entity/zombie/zombie.png", 44975, 7969893),
    ("ravager", "textures/entity/illager/ravager.png", 7697520, 5984329),
    ("skeleton", "textures/entity/skeleton/skeleton.png", 12698049, 4802889),
    ("wither_skeleton", "textures/entity/skeleton/wither_skeleton.png", 1315860, 4672845),
    ("creeper", "textures/entity/creeper/creeper.png", 894731, 0),
    ("vindicator", "textures/entity/illager/vindicator.png", 9804699, 2580065),
    ("ghast", "textures/entity/ghast/ghast.png", 16382457, 12369084),
    ("enderman", "textures/entity/enderman/enderman.png", 1447446, 0),
    ("magma_cube", "textures/entity/slime/magmacube.png", 3407872, 16579584),
    ("piglin_brute", "textures/entity/piglin/piglin_brute.png", 5843472, 16380836),
    # The chicken jockey's mount (no spawn item: the icon this makes is the kill icon's texture, never shown).
    # 1.14.4 keeps it at entity/chicken.png; newer versions have it as the temperate variant (the same pixels).
    ("chicken", ("textures/entity/chicken/chicken_temperate.png", "textures/entity/chicken.png"), 10592673, 16711680),
]
# Leather armour dye colours (DyeColor.RED and BLUE getColorValue), for the teams.
DYE_RED, DYE_BLUE = 11546150, 3949738

# Other mob textures, each in both teams' colours: the ghast's charging face and the wither, which is summoned
# rather than hatched. (name, texture, additive): the wither's shield is drawn additively at half brightness
# (WitherAuraLayer), so it's stored at half brightness.
EXTRA_MOB_TEXTURES = [
    ("ghast_shooting", "textures/entity/ghast/ghast_shooting.png", False),
    ("wither", "textures/entity/wither/wither.png", False),
    ("wither_invulnerable", "textures/entity/wither/wither_invulnerable.png", False),
    ("wither_armor", "textures/entity/wither/wither_armor.png", True),
]

# --------------------------------------------------------------------------
# Small helpers


def log(msg: str) -> None:
    print(msg, flush=True)


def sha1_of(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()


def default_minecraft_dir() -> Path:
    system = platform.system()
    if system == "Windows":
        return Path(os.environ.get("APPDATA", Path.home() / "AppData" / "Roaming")) / ".minecraft"
    if system == "Darwin":
        return Path.home() / "Library" / "Application Support" / "minecraft"
    return Path.home() / ".minecraft"


def http(url: str, data: dict | None = None, form: dict | None = None, headers: dict | None = None,
         expect_json: bool = True):
    """GET/POST with urllib. Returns parsed JSON or bytes. Raises HTTPError."""
    body = None
    hdrs = {"User-Agent": USER_AGENT, "Accept": "application/json"}
    if headers:
        hdrs.update(headers)
    if data is not None:
        body = json.dumps(data).encode()
        hdrs["Content-Type"] = "application/json"
    elif form is not None:
        body = urllib.parse.urlencode(form).encode()
        hdrs["Content-Type"] = "application/x-www-form-urlencoded"
    req = urllib.request.Request(url, data=body, headers=hdrs)
    with urllib.request.urlopen(req, timeout=60) as resp:
        raw = resp.read()
    return json.loads(raw) if expect_json else raw


# --------------------------------------------------------------------------
# Sources: where the jar, asset index and sound objects come from


class Source:
    """Abstract asset source."""

    version: str
    version_json: dict

    def jar(self) -> zipfile.ZipFile:
        raise NotImplementedError

    def asset_index(self) -> dict:
        raise NotImplementedError

    def asset_object(self, sha1: str) -> bytes:
        raise NotImplementedError


class LocalSource(Source):
    def __init__(self, mc_dir: Path, version: str, jar_override: Path | None):
        self.mc_dir = mc_dir
        self.version = version
        vdir = mc_dir / "versions" / version
        json_path = vdir / f"{version}.json"
        if not json_path.is_file():
            installed = sorted(p.name for p in (mc_dir / "versions").glob("*") if (p / f"{p.name}.jar").is_file()) \
                if (mc_dir / "versions").is_dir() else []
            raise SystemExit(
                f"Minecraft {version} is not installed in {mc_dir}.\n"
                f"Install it from the Minecraft Launcher (Installations > New > {version}, then Play once), "
                f"use --version with one of: {', '.join(installed) or 'none found'}, or use --download.")
        self.version_json = json.loads(json_path.read_text(encoding="utf-8"))
        self.jar_path = jar_override or vdir / f"{version}.jar"
        if not self.jar_path.is_file():
            raise SystemExit(f"{self.jar_path} is missing. Launch {version} once from the Minecraft Launcher.")
        expected = self.version_json.get("downloads", {}).get("client", {}).get("sha1")
        if expected and jar_override is None:
            actual = sha1_of(self.jar_path.read_bytes())
            if actual != expected:
                raise SystemExit(f"{self.jar_path} does not match Mojang's checksum ({actual} != {expected}). "
                                 f"Is it a modded jar? Repair the install from the launcher.")

    def jar(self) -> zipfile.ZipFile:
        return zipfile.ZipFile(self.jar_path)

    def asset_index(self) -> dict:
        index_id = self.version_json["assetIndex"]["id"]
        path = self.mc_dir / "assets" / "indexes" / f"{index_id}.json"
        if not path.is_file():
            raise FileNotFoundError(f"{path} is missing; launch {self.version} once to download sounds")
        return json.loads(path.read_text(encoding="utf-8"))

    def asset_object(self, sha1: str) -> bytes:
        path = self.mc_dir / "assets" / "objects" / sha1[:2] / sha1
        data = path.read_bytes()
        if sha1_of(data) != sha1:
            raise ValueError(f"asset object {sha1} is corrupt")
        return data


class DownloadSource(Source):
    """Downloads from Mojang after proving the signed-in account owns Minecraft."""

    MANIFEST = "https://piston-meta.mojang.com/mc/game/version_manifest_v2.json"
    RESOURCES = "https://resources.download.minecraft.net"

    def __init__(self, version: str, client_id: str, cache_dir: Path):
        self.version = version
        self.cache = cache_dir
        self.cache.mkdir(parents=True, exist_ok=True)
        verify_ownership(client_id)
        manifest = http(self.MANIFEST)
        entry = next((v for v in manifest["versions"] if v["id"] == version), None)
        if entry is None:
            raise SystemExit(f"Mojang has no version called {version}")
        self.version_json = self._fetch_json(entry["url"], entry.get("sha1"))
        client = self.version_json["downloads"]["client"]
        self.jar_path = self.cache / f"{version}.jar"
        self._fetch_file(client["url"], client["sha1"], self.jar_path)
        self._index = None

    def _fetch_json(self, url: str, sha1: str | None) -> dict:
        raw = http(url, expect_json=False)
        if sha1 and sha1_of(raw) != sha1:
            raise SystemExit(f"checksum mismatch for {url}")
        return json.loads(raw)

    def _fetch_file(self, url: str, sha1: str, dest: Path) -> bytes:
        if dest.is_file():
            data = dest.read_bytes()
            if sha1_of(data) == sha1:
                return data
        log(f"  downloading {url}")
        data = http(url, expect_json=False)
        if sha1_of(data) != sha1:
            raise SystemExit(f"checksum mismatch for {url}")
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(data)
        return data

    def jar(self) -> zipfile.ZipFile:
        return zipfile.ZipFile(self.jar_path)

    def asset_index(self) -> dict:
        if self._index is None:
            info = self.version_json["assetIndex"]
            self._index = self._fetch_json(info["url"], info.get("sha1"))
        return self._index

    def asset_object(self, sha1: str) -> bytes:
        return self._fetch_file(f"{self.RESOURCES}/{sha1[:2]}/{sha1}", sha1, self.cache / "objects" / sha1[:2] / sha1)


def verify_ownership(client_id: str) -> None:
    """Microsoft -> Xbox Live -> XSTS -> Minecraft Services, then check entitlements."""
    log("Signing in with your Microsoft account to confirm you own Minecraft...")
    try:
        device = http("https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode",
                      form={"client_id": client_id, "scope": "XboxLive.signin offline_access"})
        log(f"\n  {device['message']}\n")
        interval = int(device.get("interval", 5))
        deadline = time.time() + int(device.get("expires_in", 900))
        ms_token = None
        while time.time() < deadline:
            time.sleep(interval)
            try:
                tok = http("https://login.microsoftonline.com/consumers/oauth2/v2.0/token", form={
                    "grant_type": "urn:ietf:params:oauth:grant-type:device_code",
                    "client_id": client_id,
                    "device_code": device["device_code"],
                })
                ms_token = tok["access_token"]
                break
            except urllib.error.HTTPError as e:
                err = json.loads(e.read() or b"{}").get("error")
                if err == "authorization_pending":
                    continue
                if err == "slow_down":
                    interval += 5
                    continue
                raise SystemExit(f"Microsoft sign-in failed: {err}")
        if ms_token is None:
            raise SystemExit("Microsoft sign-in timed out")

        xbl = http("https://user.auth.xboxlive.com/user/authenticate", data={
            "Properties": {"AuthMethod": "RPS", "SiteName": "user.auth.xboxlive.com", "RpsTicket": f"d={ms_token}"},
            "RelyingParty": "http://auth.xboxlive.com",
            "TokenType": "JWT",
        })
        uhs = xbl["DisplayClaims"]["xui"][0]["uhs"]
        try:
            xsts = http("https://xsts.auth.xboxlive.com/xsts/authorize", data={
                "Properties": {"SandboxId": "RETAIL", "UserTokens": [xbl["Token"]]},
                "RelyingParty": "rp://api.minecraftservices.com/",
                "TokenType": "JWT",
            })
        except urllib.error.HTTPError as e:
            xerr = json.loads(e.read() or b"{}").get("XErr")
            reasons = {2148916233: "this Microsoft account has no Xbox profile",
                       2148916238: "child accounts must be added to a Family by an adult"}
            raise SystemExit(f"Xbox Live refused the sign-in: {reasons.get(xerr, xerr)}")
        mc = http("https://api.minecraftservices.com/authentication/login_with_xbox",
                  data={"identityToken": f"XBL3.0 x={uhs};{xsts['Token']}"})
        ents = http("https://api.minecraftservices.com/entitlements/mcstore",
                    headers={"Authorization": f"Bearer {mc['access_token']}"})
    except urllib.error.HTTPError as e:
        if e.code == 403 and "minecraftservices" in e.geturl():
            raise SystemExit("Minecraft Services rejected this Azure app id. New apps must be approved by Mojang: "
                             "https://aka.ms/mce-reviewappid")
        raise SystemExit(f"Sign-in failed: HTTP {e.code} from {e.geturl()}")
    names = {item.get("name") for item in ents.get("items", [])}
    if not names & {"product_minecraft", "game_minecraft"}:
        raise SystemExit("This Microsoft account does not own Minecraft: Java Edition.")
    log("  Ownership confirmed.")


# --------------------------------------------------------------------------
# Textures


def hue_recolor(img, degrees, v_scale=(7, 10), v_add=30):
    """The image turned to one hue (0-360) and darkened (value * num // den + add), alpha kept."""
    rgba = img.convert("RGBA")
    h, s, v = rgba.convert("RGB").convert("HSV").split()
    hue = round(degrees * 255 / 360)
    h = h.point(lambda _: hue)
    v = v.point(lambda x: min(255, x * v_scale[0] // v_scale[1] + v_add))
    out = Image.merge("HSV", (h, s, v)).convert("RGB").convert("RGBA")
    out.putalpha(rgba.getchannel("A"))
    return out


def purple_recolor(img):
    """A purple version of an item sprite: hue to purple, a little darker, alpha kept."""
    return hue_recolor(img, 275)


# The team planks are the nether's crimson (RED) and warped (BLU) planks, which only 1.16+ has.
# Older versions get Oak Planks turned to their hues.
TEAM_PLANKS_HUE = {"crimson_planks": 340, "warped_planks": 175}


def read_png(jar: zipfile.ZipFile, path: str) -> Image.Image | None:
    full = f"assets/minecraft/{path}"
    try:
        return Image.open(io.BytesIO(jar.read(full))).convert("RGBA")
    except KeyError:
        return None


def read_mcmeta(jar: zipfile.ZipFile, path: str) -> dict:
    try:
        return json.loads(jar.read(f"assets/minecraft/{path}.mcmeta"))
    except KeyError:
        return {}


def animation_frames(img: Image.Image, meta: dict) -> tuple[list[Image.Image], int]:
    """Split a vertical animation strip; returns frames in play order and ticks per frame."""
    w, h = img.size
    if h <= w or "animation" not in meta:
        return [img], 0
    tiles = [img.crop((0, i * w, w, (i + 1) * w)) for i in range(h // w)]
    anim = meta["animation"]
    frametime = int(anim.get("frametime", 1))
    order = anim.get("frames") or list(range(len(tiles)))
    frames = []
    for f in order:
        index = f["index"] if isinstance(f, dict) else f
        frames.append(tiles[index])
    return frames, frametime


def build_sheet(jar: zipfile.ZipFile, sheet: str, sprites: list[tuple]) -> Image.Image | None:
    img = read_png(jar, f"textures/gui/{sheet}.png")
    if img is not None:
        return img
    out = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    found = 0
    for name, x, y, w, h in sprites:
        sprite = read_png(jar, f"textures/gui/sprites/{name}.png")
        if sprite is None:
            continue
        found += 1
        sprite = sprite.crop((0, 0, min(w, sprite.width), min(h, sprite.height)))
        out.paste(sprite, (x, y))
    return out if found else None


def build_switcher_sheet(jar: zipfile.ZipFile) -> Image.Image | None:
    """The Spawn Egg Chicken's menu (hud_steve.cpp DrawEggMenu): Minecraft's game mode switcher. Its panel at 0, 0
    (gamemode_switcher.png), a slot at 0, 128 and the selection frame at 26, 128 (1.20.2+ keeps those two as sprites)."""
    panel = read_png(jar, "textures/gui/container/gamemode_switcher.png")
    slot = read_png(jar, "textures/gui/sprites/gamemode_switcher/slot.png")
    selection = read_png(jar, "textures/gui/sprites/gamemode_switcher/selection.png")
    if panel is None or slot is None or selection is None:
        return None
    out = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
    out.paste(panel.convert("RGBA").crop((0, 0, 128, 128)), (0, 0))
    out.paste(slot.convert("RGBA"), (0, 128))
    out.paste(selection.convert("RGBA"), (26, 128))
    return out


VTF_FLAG_POINTSAMPLE = 0x0001
VTF_FLAG_CLAMPS = 0x0004
VTF_FLAG_CLAMPT = 0x0008
VTF_FLAG_NOMIP = 0x0100
VTF_FLAG_NOLOD = 0x0200
VTF_FLAG_EIGHTBITALPHA = 0x2000
IMAGE_FORMAT_BGRA8888 = 12


def write_vtf(path: Path, frames: list[Image.Image], clamp: bool = False) -> None:
    """Uncompressed BGRA8888 VTF 7.2, one mip level, point-sampled (pixel art)."""
    w, h = frames[0].size
    for side in (w, h):
        if side & (side - 1):
            raise ValueError(f"{path.name}: {w}x{h} is not a power of two")
    flags = VTF_FLAG_POINTSAMPLE | VTF_FLAG_NOMIP | VTF_FLAG_NOLOD
    if clamp:
        flags |= VTF_FLAG_CLAMPS | VTF_FLAG_CLAMPT
    if any(f.getextrema()[3][0] < 255 for f in frames):
        flags |= VTF_FLAG_EIGHTBITALPHA
    # Reflectivity: average linear colour of the first frame.
    px = frames[0].convert("RGB").resize((1, 1), Image.BOX).getpixel((0, 0))
    reflect = [(c / 255.0) ** 2.2 for c in px]
    header = struct.pack(
        "<4s2I I HH I HH 4x 3f 4x f I B I BB H",
        b"VTF\0", 7, 2,
        80,                      # header size
        w, h, flags,
        len(frames), 0,          # frames, first frame
        *reflect,
        1.0,                     # bumpmap scale
        IMAGE_FORMAT_BGRA8888,
        1,                       # mip count
        0xFFFFFFFF,              # no low-res thumbnail
        0, 0,
        1,                       # depth
    )
    header = header.ljust(80, b"\0")
    data = bytearray()
    for frame in frames:
        r, g, b, a = frame.split()
        data += Image.merge("RGBA", (b, g, r, a)).tobytes()
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(header + bytes(data))


def write_vmt(path: Path, shader: str, params: dict[str, str], proxies: str = "") -> None:
    lines = [f'"{shader}"', "{"]
    if "vgui" in path.parts:
        # Pixel art on the HUD: no filtering or mips, so neighbouring sprites never bleed in.
        params = {"$pointsample": "1", "$nomip": "1", "$nolod": "1", **params}
    lines +=[f'\t"{k}" "{v}"' for k, v in params.items()]
    if proxies:
        lines.append(proxies)
    lines.append("}")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def iso_icon(top: Image.Image, left: Image.Image, right: Image.Image, size: int = 64, w: float = 1.0, f: float = 1.0) -> Image.Image:
    """Minecraft's GUI block-item view (rotated 30/225 degrees): the top, left and right faces of a cube.
    w scales the width and f the height (a pressure plate is 14/16 wide and 1/16 tall)."""
    W = H = size
    cx = W / 2
    hx, hy = w * W / 2, w * H / 4
    sh = H / 2 * f
    cy = (H - (2 * hy + sh)) / 2 + hy
    out = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    px = out.load()
    tex = {k: v.convert("RGBA").crop((0, 0, v.width, v.width)) for k, v in (("t", top), ("l", left), ("r", right))}
    # (origin, u axis, v axis, texture, shade)
    L, T, R, B = (cx - hx, cy), (cx, cy - hy), (cx + hx, cy), (cx, cy + hy)
    faces = [
        (L, (T[0] - L[0], T[1] - L[1]), (B[0] - L[0], B[1] - L[1]), tex["t"], 1.0),
        (L, (B[0] - L[0], B[1] - L[1]), (0.0, sh), tex["l"], 0.8),
        (B, (R[0] - B[0], R[1] - B[1]), (0.0, sh), tex["r"], 0.6),
    ]
    for y in range(H):
        for x in range(W):
            X, Y = x + 0.5, y + 0.5
            for o, a, b, img, shade in faces:
                det = a[0] * b[1] - a[1] * b[0]
                if abs(det) < 1e-9:
                    continue
                dx, dy = X - o[0], Y - o[1]
                u = (dx * b[1] - dy * b[0]) / det
                v = (a[0] * dy - a[1] * dx) / det
                if 0 <= u < 1 and 0 <= v < 1:
                    r, g, bl, al = img.getpixel((int(u * img.width), int(v * img.height)))
                    px[x, y] = (int(r * shade), int(g * shade), int(bl * shade), al)
                    break
    return out


def iso_scene(cubes, size: int) -> Image.Image:
    """Several cubes in iso_icon's view, drawn back to front: each is (x, y, z, edge, top, left, right) in blocks,
    x running toward the bottom right of the picture, z toward the top right, y up. The scene is scaled to fit."""
    E, N, U = (1.0, 0.5), (1.0, -0.5), (0.0, -1.0)  # screen offset per block along x, z and y (unscaled)
    def proj(x, y, z):
        return (x * E[0] + z * N[0] + y * U[0], x * E[1] + z * N[1] + y * U[1])
    pts = [proj(x + dx * e, y + dy * e, z + dz * e) for x, y, z, e, *_ in cubes
           for dx in (0, 1) for dy in (0, 1) for dz in (0, 1)]
    minx, maxx = min(p[0] for p in pts), max(p[0] for p in pts)
    miny, maxy = min(p[1] for p in pts), max(p[1] for p in pts)
    scale = size * 0.94 / max(maxx - minx, maxy - miny)
    ox = (size - (maxx - minx) * scale) / 2 - minx * scale
    oy = (size - (maxy - miny) * scale) / 2 - miny * scale
    out = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    px = out.load()
    def screen(p):
        return (ox + p[0] * scale, oy + p[1] * scale)
    # Farthest first: lower x, higher z, lower y.
    for x, y, z, e, top, left, right in sorted(cubes, key=lambda c: (c[0] - c[2] + c[1])):
        top_o = screen(proj(x, y + e, z + e))
        faces = [
            (top_o, (E[0] * e * scale, E[1] * e * scale), (-N[0] * e * scale, -N[1] * e * scale), top, 1.0),
            (screen(proj(x, y + e, z)), (E[0] * e * scale, E[1] * e * scale), (-U[0] * e * scale, -U[1] * e * scale), left, 0.8),
            (screen(proj(x + e, y + e, z)), (N[0] * e * scale, N[1] * e * scale), (-U[0] * e * scale, -U[1] * e * scale), right, 0.6),
        ]
        for o, a, b, img, shade in faces:
            img = img.convert("RGBA")
            det = a[0] * b[1] - a[1] * b[0]
            if abs(det) < 1e-9:
                continue
            xs = [o[0], o[0] + a[0], o[0] + b[0], o[0] + a[0] + b[0]]
            ys = [o[1], o[1] + a[1], o[1] + b[1], o[1] + a[1] + b[1]]
            for py in range(max(0, int(min(ys))), min(size, int(max(ys)) + 1)):
                for qx in range(max(0, int(min(xs))), min(size, int(max(xs)) + 1)):
                    dx, dy = qx + 0.5 - o[0], py + 0.5 - o[1]
                    u = (dx * b[1] - dy * b[0]) / det
                    v = (a[0] * dy - a[1] * dx) / det
                    if 0 <= u < 1 and 0 <= v < 1:
                        r, g, bl, al = img.getpixel((min(img.width - 1, int(u * img.width)), min(img.height - 1, int(v * img.height))))
                        if al > 0:
                            px[qx, py] = (int(r * shade), int(g * shade), int(bl * shade), 255)
    return out


def first_frame(img: Image.Image) -> Image.Image:
    return img.crop((0, 0, img.width, img.width))


def find_block(jar: zipfile.ZipFile, name: str) -> tuple[Image.Image | None, str | None]:
    """A BLOCK_TEXTURES image and its path in the jar (None for a recolor); the team planks fall back to oak."""
    for candidate in BLOCK_TEXTURES.get(name, []):
        img = read_png(jar, candidate)
        if img is not None:
            return img, candidate
    if name in TEAM_PLANKS_HUE:
        oak, _ = find_block(jar, "oak_planks")
        if oak is not None:
            return hue_recolor(first_frame(oak), TEAM_PLANKS_HUE[name], (8, 10), 0), None
    return None, None


def extract_textures(jar: zipfile.ZipFile, out: Path, manifest: dict) -> None:
    log("Textures:")
    missing = []
    for name in BLOCK_TEXTURES:
        img, path = find_block(jar, name)
        if img is None:
            missing.append(name)
            continue
        frames, frametime = animation_frames(img, read_mcmeta(jar, path)) if path else ([img], 0)
        write_vtf(out / "materials/steve/blocks" / f"{name}.vtf", frames)
        params = {"$basetexture": f"steve/blocks/{name}", "$vertexcolor": "1"}
        proxies = ""
        if name in CUTOUT_TEXTURES:
            params.update({"$alphatest": "1", "$nocull": "1"})
        if len(frames) > 1:
            fps = 20.0 / max(frametime, 1)
            proxies = ('\t"Proxies"\n\t{\n\t\t"AnimatedTexture"\n\t\t{\n'
                       '\t\t\t"animatedtexturevar" "$basetexture"\n'
                       '\t\t\t"animatedtextureframenumvar" "$frame"\n'
                       f'\t\t\t"animatedtextureframerate" "{fps:g}"\n\t\t}}\n\t}}')
        write_vmt(out / "materials/steve/blocks" / f"{name}.vmt", "UnlitGeneric", params, proxies)
        manifest["files"].append(f"materials/steve/blocks/{name}.vtf")
        if name in ("fire_0", "fire_1"):
            # Flint and steel's fire in each team's colours (tools/recolor_team_assets.py).
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import recolor_team_assets as team
            for team_name, mapper in (("red", team.fire_red), ("blu", team.fire_blu)):
                tinted = [team.recolor(f.convert("RGBA"), mapper) for f in frames]
                write_vtf(out / "materials/steve/blocks" / f"{name}_{team_name}.vtf", tinted)
                write_vmt(out / "materials/steve/blocks" / f"{name}_{team_name}.vmt", "UnlitGeneric",
                          {**params, "$basetexture": f"steve/blocks/{name}_{team_name}"}, proxies)
                manifest["files"].append(f"materials/steve/blocks/{name}_{team_name}.vtf")
        if name in ("tnt_side", "tnt_top", "tnt_bottom"):
            # BLU's TNT (the stock texture is RED's): tools/recolor_team_assets.py.
            sys.path.insert(0, str(Path(__file__).resolve().parent))
            import recolor_team_assets as team
            tinted = [team.recolor(f.convert("RGBA"), team.tnt_blu) for f in frames]
            write_vtf(out / "materials/steve/blocks" / f"{name}_blu.vtf", tinted)
            write_vmt(out / "materials/steve/blocks" / f"{name}_blu.vmt", "UnlitGeneric",
                      {**params, "$basetexture": f"steve/blocks/{name}_blu"}, proxies)
            manifest["files"].append(f"materials/steve/blocks/{name}_blu.vtf")
        log(f"  {name:<18} {img.width}x{img.height}" + (f", {len(frames)} frames" if len(frames) > 1 else ""))

    # HUD item icons: vgui materials over the block textures (and the minecart item).
    cart_item = read_png(jar, "textures/item/minecart.png") or read_png(jar, "textures/items/minecart_normal.png")
    if cart_item is not None:
        write_vtf(out / "materials/steve/items/minecart.vtf", [cart_item])
        manifest["files"].append("materials/steve/items/minecart.vtf")
    # Held-item sprites: the hotbar icons (vgui) and the first-person item models (world materials).
    ITEM_SPRITES = (
        ("sword", ["iron_sword"], True), ("bow", ["bow"], True), ("crossbow", ["crossbow_standby", "crossbow"], True),
        ("fishing_rod", ["fishing_rod"], True), ("flint_and_steel", ["flint_and_steel"], True),
        ("bow_pulling_0", ["bow_pulling_0"], True), ("bow_pulling_1", ["bow_pulling_1"], True),
        ("bow_pulling_2", ["bow_pulling_2"], True),
        # The bow's and crossbow's hotbar icons follow the draw and load too (bow.json's and crossbow.json's overrides).
        ("crossbow_pulling_0", ["crossbow_pulling_0"], True), ("crossbow_pulling_1", ["crossbow_pulling_1"], True),
        ("crossbow_pulling_2", ["crossbow_pulling_2"], True), ("crossbow_arrow", ["crossbow_arrow"], True),
        ("ender_pearl", ["ender_pearl"], True), ("goat_horn", ["goat_horn"], True),
        # Weapons Steve's mobs hold (mobs.h): the wither skeleton's sword and the vindicator's axe.
        ("stone_sword", ["stone_sword"], False), ("iron_axe", ["iron_axe"], False),
        ("golden_axe", ["golden_axe"], False),  # the piglin brute's
        # The Crafter's alternate melee weapons. Versions before 1.16 have no netherite hoe: it is the diamond hoe in purple.
        ("diamond_axe", ["diamond_axe"], True), ("diamond_pickaxe", ["diamond_pickaxe"], True),
        ("netherite_hoe", ["netherite_hoe", "diamond_hoe"], True),
        # 1.21+: the mace (melee) and wind charge (secondary).
        ("mace", ["mace"], True), ("wind_charge", ["wind_charge"], True),
    )
    sprite_imgs = {}
    for icon, names, vgui in ITEM_SPRITES:
        img = None
        for n in names:
            img = read_png(jar, f"textures/item/{n}.png") or read_png(jar, f"textures/items/{n}.png")
            if img is not None:
                if n != names[0]:
                    img = purple_recolor(img)  # only the netherite hoe has a stand-in
                break
        if img is None:
            missing.append(icon)
            continue
        sprite_imgs[icon] = img
        write_vtf(out / "materials/steve/items" / f"{icon}.vtf", [img])
        write_vmt(out / "materials/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
            "$basetexture": f"steve/items/{icon}", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
        if vgui:
            write_vmt(out / "materials/vgui/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
                "$basetexture": f"steve/items/{icon}", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
                "$ignorez": "1", "$nocull": "1"})
        manifest["files"].append(f"materials/steve/items/{icon}.vtf")
    # Minecraft's explosion particle (textures/particle/explosion_0..15), drawn by the client's explosion effect.
    # and the wind charge's gust (textures/particle/gust_0..11).
    for name in [f"explosion_{n}" for n in range(16)] + [f"gust_{n}" for n in range(12)] + ["critical_hit"]:
        img = read_png(jar, f"textures/particle/{name}.png")
        if img is None:
            missing.append(name)
            continue
        write_vtf(out / "materials/steve/items" / f"{name}.vtf", [img])
        write_vmt(out / "materials/steve/items" / f"{name}.vmt", "UnlitGeneric", {
            "$basetexture": f"steve/items/{name}", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
        manifest["files"].append(f"materials/steve/items/{name}.vtf")
    # The ghast fireball weapon: the fire charge in each team's colours (tools/recolor_team_assets.py),
    # for the hotbar icon, the held item and the fireball in flight.
    team_sprites = []
    fire_charge = read_png(jar, "textures/item/fire_charge.png")
    if fire_charge is None:
        missing.append("fire_charge")
    else:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from recolor_team_assets import recolor, fire_charge_red, fire_charge_blu
        for icon, mapper in (("fire_charge_red", fire_charge_red), ("fire_charge_blu", fire_charge_blu)):
            img = recolor(fire_charge.convert("RGBA"), mapper)
            team_sprites.append((icon, img))
            write_vtf(out / "materials/steve/items" / f"{icon}.vtf", [img])
            write_vmt(out / "materials/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
                "$basetexture": f"steve/items/{icon}", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
            write_vmt(out / "materials/vgui/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
                "$basetexture": f"steve/items/{icon}", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
                "$ignorez": "1", "$nocull": "1"})
            manifest["files"].append(f"materials/steve/items/{icon}.vtf")
    # Steve's mobs: the entity texture in each team's colours, and the spawn egg (template_spawn_egg:
    # spawn_egg tinted with the first colour, spawn_egg_overlay over it tinted with the second).
    egg_base, egg_overlay = read_png(jar, "textures/item/spawn_egg.png"), read_png(jar, "textures/item/spawn_egg_overlay.png")
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import recolor_team_assets as team_recolors
    def tint_rgb(img, rgb):
        r, g, b, a = img.convert("RGBA").split()
        tr, tg, tb = (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255
        return Image.merge("RGBA", (r.point(lambda c: c * tr // 255), g.point(lambda c: c * tg // 255),
                                    b.point(lambda c: c * tb // 255), a))
    for mob, path, color1, color2 in MOBS:
        img = None
        for candidate in ((path,) if isinstance(path, str) else path):
            img = img or read_png(jar, candidate)
        if img is None:
            missing.append(mob)
        else:
            img = img.convert("RGBA")
            if mob == "enderman":
                # The eyes are a separate fullbright layer (EnderEyesLayer); Steve draws one texture, so bake them in.
                eyes = read_png(jar, "textures/entity/enderman/enderman_eyes.png")
                if eyes is not None:
                    img.alpha_composite(eyes.convert("RGBA"))
            blu_mapper = getattr(team_recolors, f"{mob}_blu", None)
            blu_img = team_recolors.recolor(img, blu_mapper) if blu_mapper else img
            for team, team_img in (("blu", blu_img), ("red", team_recolors.recolor(img, getattr(team_recolors, f"{mob}_red")))):
                rel = f"steve/mobs/{mob}_{team}"
                write_vtf(out / "materials" / f"{rel}.vtf", [team_img])
                write_vmt(out / "materials" / f"{rel}.vmt", "UnlitGeneric", {
                    "$basetexture": rel, "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
                manifest["files"].append(f"materials/{rel}.vtf")
        # 1.21.5+ ships one finished texture per egg; older versions tint the shared template.
        egg = read_png(jar, f"textures/item/{mob}_spawn_egg.png")
        if egg is not None:
            egg = egg.convert("RGBA")
        elif egg_base is None or egg_overlay is None:
            missing.append(f"{mob}_spawn_egg")
            continue
        else:
            egg = tint_rgb(egg_base, color1)
            egg.alpha_composite(tint_rgb(egg_overlay, color2))
        icon = f"{mob}_spawn_egg"
        sprite_imgs[icon] = egg
        write_vtf(out / "materials/steve/items" / f"{icon}.vtf", [egg])
        write_vmt(out / "materials/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
            "$basetexture": f"steve/items/{icon}", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
        write_vmt(out / "materials/vgui/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
            "$basetexture": f"steve/items/{icon}", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
            "$ignorez": "1", "$nocull": "1"})
        manifest["files"].append(f"materials/steve/items/{icon}.vtf")
        team_sprites.append((icon, egg))  # gets a sprite mask for the 3D held item
    # Leather armour for players with their own skin (BipedArmorLayer): layer 1 is the helmet, chestplate and
    # boots, layer 2 the leggings. The base is dyed by multiplying it with the dye's colour, the overlay (the
    # undyed seams and buttons) is drawn untinted. Teams are red and blue dye. 1.21.2+ moved the textures.
    for layer, candidates in ((1, ("textures/models/armor/leather_layer_1", "textures/entity/equipment/humanoid/leather")),
                              (2, ("textures/models/armor/leather_layer_2", "textures/entity/equipment/humanoid_leggings/leather"))):
        base = overlay = None
        for cand in candidates:
            base = base or read_png(jar, cand + ".png")
            overlay = overlay or read_png(jar, cand + "_overlay.png")
        if base is None:
            missing.append(f"leather_armor_layer_{layer}")
            continue
        variants = [(f"leather_{layer}_red", tint_rgb(base, DYE_RED)), (f"leather_{layer}_blu", tint_rgb(base, DYE_BLUE))]
        if overlay is not None:
            variants.append((f"leather_{layer}_overlay", overlay.convert("RGBA")))
        for name, img in variants:
            write_vtf(out / "materials/steve/armor" / f"{name}.vtf", [img])
            write_vmt(out / "materials/steve/armor" / f"{name}.vmt", "UnlitGeneric", {
                "$basetexture": f"steve/armor/{name}", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
            manifest["files"].append(f"materials/steve/armor/{name}.vtf")
    if cart_item is not None:
        write_vmt(out / "materials/steve/items/minecart.vmt", "UnlitGeneric", {
            "$basetexture": "steve/items/minecart", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
    # Hotbar block icons are drawn like Minecraft's GUI: an isometric cube, not the flat face.
    def block_png(name):
        img, _ = find_block(jar, name)
        return first_frame(img) if img is not None else None

    def write_icon(icon, img):
        write_vtf(out / "materials/vgui/steve/items" / f"{icon}.vtf", [img], clamp=True)
        write_vmt(out / "materials/vgui/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
            "$basetexture": f"vgui/steve/items/{icon}", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
            "$ignorez": "1", "$nocull": "1", "$pointsample": "0"})
        manifest["files"].append(f"materials/vgui/steve/items/{icon}.vtf")

    iso_icons = {}
    for c in WOOL_COLORS:
        wool = block_png(f"{c}_wool")
        if wool is not None:
            iso_icons[f"{c}_wool"] = iso_icon(wool, wool, wool)
            write_icon(f"{c}_wool", iso_icons[f"{c}_wool"])
    tnt_side, tnt_top, planks = block_png("tnt_side"), block_png("tnt_top"), block_png("oak_planks")
    if tnt_side is not None and tnt_top is not None:
        iso_icons["tnt_side"] = iso_icon(tnt_top, tnt_side, tnt_side)
        write_icon("tnt_side", iso_icons["tnt_side"])
        # BLU's hotbar TNT: the same cube in the recoloured textures (hud_steve.cpp picks it by team).
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import recolor_team_assets as team
        write_icon("tnt_side_blu", iso_icon(team.recolor(tnt_top, team.tnt_blu), team.recolor(tnt_side, team.tnt_blu),
                                            team.recolor(tnt_side, team.tnt_blu)))
    if planks is not None:
        write_icon("oak_planks", iso_icon(planks, planks, planks, w=14 / 16, f=1 / 16))
    for name in ("ice", "crimson_planks", "warped_planks", "end_stone", "obsidian"):
        face = block_png(name)
        if face is not None:
            iso_icons[name] = iso_icon(face, face, face)
            write_icon(name, iso_icons[name])
    # Mob textures beyond each mob's own (EXTRA_MOB_TEXTURES), in both teams' colours.
    for name, path, additive in EXTRA_MOB_TEXTURES:
        img = read_png(jar, path)
        if img is None:
            missing.append(name)
            continue
        img = img.convert("RGBA")
        blu_mapper = getattr(team_recolors, f"{name}_blu", None)
        for team, mapper in (("blu", blu_mapper), ("red", getattr(team_recolors, f"{name}_red"))):
            team_img = team_recolors.recolor(img, mapper) if mapper else img
            if additive:
                r, g, b, a = team_img.split()
                team_img = Image.merge("RGBA", (r.point(lambda c: c // 2), g.point(lambda c: c // 2), b.point(lambda c: c // 2), a))
            rel = f"steve/mobs/{name}_{team}"
            write_vtf(out / "materials" / f"{rel}.vtf", [team_img])
            params = {"$basetexture": rel, "$vertexcolor": "1", "$nocull": "1"}
            params.update({"$additive": "1", "$translucent": "1"} if additive else {"$alphatest": "1"})
            write_vmt(out / "materials" / f"{rel}.vmt", "UnlitGeneric", params)
            manifest["files"].append(f"materials/{rel}.vtf")
    # The wind charge projectile's model texture (1.21+): translucent, and the game scrolls it.
    wind_img = read_png(jar, "textures/entity/projectiles/wind_charge.png")
    if wind_img is None:
        missing.append("wind_charge_model")
    else:
        rel = "steve/projectiles/wind_charge"
        write_vtf(out / "materials" / f"{rel}.vtf", [wind_img.convert("RGBA")])
        write_vmt(out / "materials" / f"{rel}.vmt", "UnlitGeneric", {
            "$basetexture": rel, "$vertexcolor": "1", "$vertexalpha": "1", "$nocull": "1", "$translucent": "1"})
        manifest["files"].append(f"materials/{rel}.vtf")
    # The Wither's spawn egg: 1.21.5+ has a texture for it. Older versions don't, so the item falls back to the
    # T of soul sand with three wither skeleton skulls on top that summons it, as Minecraft draws blocks in the
    # inventory. The skulls are SkullModel's 8x8x8 head (the wither skeleton texture's head, face toward the
    # viewer's left). The files keep the name wither_summon either way.
    summon = summon_large = read_png(jar, "textures/item/wither_spawn_egg.png")
    if summon is not None:
        summon = summon_large = summon.convert("RGBA")
    else:
        soul_sand = read_png(jar, "textures/block/soul_sand.png")
        skull_tex = read_png(jar, "textures/entity/skeleton/wither_skeleton.png")
        if soul_sand is None or skull_tex is None:
            missing.append("wither_spawn_egg")
        else:
            skull_tex = skull_tex.convert("RGBA")
            skull_top, skull_face, skull_side = skull_tex.crop((8, 0, 16, 8)), skull_tex.crop((8, 8, 16, 16)), skull_tex.crop((0, 8, 8, 16))
            cubes = [(0, 0, 0, 1, soul_sand, soul_sand, soul_sand)]
            cubes += [(x, 1, 0, 1, soul_sand, soul_sand, soul_sand) for x in (-1, 0, 1)]
            cubes += [(x + 0.25, 2, 0.25, 0.5, skull_top, skull_face, skull_side) for x in (-1, 0, 1)]
            summon, summon_large = iso_scene(cubes, 64), iso_scene(cubes, 512)
    if summon is not None:
        sprite_imgs["wither_summon"] = summon
        write_vtf(out / "materials/steve/items/wither_summon.vtf", [summon])
        write_vmt(out / "materials/steve/items/wither_summon.vmt", "UnlitGeneric", {
            "$basetexture": "steve/items/wither_summon", "$alphatest": "1", "$nocull": "1", "$vertexcolor": "1"})
        write_vmt(out / "materials/vgui/steve/items/wither_summon.vmt", "UnlitGeneric", {
            "$basetexture": "steve/items/wither_summon", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
            "$ignorez": "1", "$nocull": "1"})
        manifest["files"].append("materials/steve/items/wither_summon.vtf")
        team_sprites.append(("wither_summon", summon))  # the 3D held item's mask
        iso_icons["wither_summon_large"] = summon_large
    for icon, base in [("rail", "steve/blocks/rail"), ("ladder", "steve/blocks/ladder"), ("minecart", "steve/items/minecart")]:
        if icon == "minecart" and cart_item is None:
            continue
        write_vmt(out / "materials/vgui/steve/items" / f"{icon}.vmt", "UnlitGeneric", {
            "$basetexture": base, "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
            "$ignorez": "1", "$nocull": "1",
        })

    # Backpack icons for Steve's TF2 items (scripts/items/items_steve.txt, image_inventory
    # "backpack/steve/<name>"), shown by TF2's loadout screen and item picker: the item sprite or
    # block icon scaled up without smoothing, 128x128 plus the 512x512 "_large" variant.
    backpack = {name: sprite_imgs.get(name) for name in ("bow", "crossbow", "ender_pearl", "fishing_rod", "sword", "diamond_axe", "diamond_pickaxe", "netherite_hoe", "mace", "wind_charge")}
    backpack["fire_charge_red"] = dict(team_sprites).get("fire_charge_red")
    backpack["tnt_side"] = iso_icons.get("tnt_side")
    backpack["wool"] = iso_icons.get("red_wool")
    for name, icon in (("ice", "ice"), ("planks", "crimson_planks"), ("end_stone", "end_stone"), ("obsidian", "obsidian")):
        backpack[name] = iso_icons.get(icon)
    backpack["rail"] = block_png("rail")
    backpack["ladder"] = block_png("ladder")
    for mob, *_ in MOBS:
        backpack[f"{mob}_spawn_egg"] = sprite_imgs.get(f"{mob}_spawn_egg")
    backpack["wither_summon"] = iso_icons.get("wither_summon_large")
    for name, img in backpack.items():
        if img is None:
            continue
        for suffix, size in (("", 128), ("_large", 512)):
            rel = f"backpack/steve/{name}{suffix}"
            write_vtf(out / "materials" / f"{rel}.vtf", [img.convert("RGBA").resize((size, size), Image.NEAREST)], clamp=True)
            write_vmt(out / "materials" / f"{rel}.vmt", "UnlitGeneric", {
                "$basetexture": rel, "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
                "$no_fullbright": "1", "$ignorez": "1"})
            manifest["files"].append(f"materials/{rel}.vtf")
    log(f"  backpack icons     {len([i for i in backpack.values() if i is not None])} Steve items, 128 and 512 px")

    # Block-breaking cracks (destroy_stage_0..9), drawn over the block being mined.
    for n in range(10):
        img = read_png(jar, f"textures/block/destroy_stage_{n}.png") or read_png(jar, f"textures/blocks/destroy_stage_{n}.png")
        if img is None:
            missing.append(f"destroy_stage_{n}")
            continue
        write_vtf(out / "materials/steve/destroy" / f"stage_{n}.vtf", [img], clamp=True)
        write_vmt(out / "materials/steve/destroy" / f"stage_{n}.vmt", "UnlitGeneric", {
            "$basetexture": f"steve/destroy/stage_{n}", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1",
            "$nocull": "1", "$depthbias": "1"})
        manifest["files"].append(f"materials/steve/destroy/stage_{n}.vtf")

    # Opaque-pixel masks of the held sprites: the game extrudes them into thin 3D items (ItemModelGenerator).
    masks = []
    sprite_sources = [("rail", block_png("rail")), ("ladder", block_png("ladder"))]
    for icon, names, _ in ITEM_SPRITES:
        img = None
        for n in names:
            img = read_png(jar, f"textures/item/{n}.png") or read_png(jar, f"textures/items/{n}.png")
            if img is not None:
                break
        sprite_sources.append((icon, img))
    sprite_sources.extend(team_sprites)
    for name, img in sprite_sources:
        if img is None:
            continue
        img = img.convert("RGBA")
        bits = "".join("1" if img.getpixel((x, y))[3] > 127 else "0" for y in range(img.height) for x in range(img.width))
        masks.append(f"{name} {img.width} {img.height} {bits}")
    mask_path = out / "scripts/steve_sprite_masks.txt"
    mask_path.parent.mkdir(parents=True, exist_ok=True)
    mask_path.write_text(chr(10).join(masks) + chr(10), encoding="utf-8")
    manifest["files"].append("scripts/steve_sprite_masks.txt")

    icons_img = None
    for sheet, sprites in (("icons", ICONS_SPRITES), ("icons_blu", None), ("widgets", WIDGETS_SPRITES), ("bars", BARS_SPRITES), ("switcher", None)):
        if sheet == "icons_blu":
            # BLU's hearts: the icons sheet with its red pixels shifted to blue (tools/recolor_team_assets.py).
            import recolor_team_assets as team
            img = team.recolor(icons_img.convert("RGBA"), team.tnt_blu) if icons_img is not None else None
        elif sheet == "switcher":
            img = build_switcher_sheet(jar)
        else:
            img = build_sheet(jar, sheet, sprites)
            if sheet == "icons":
                icons_img = img
        if img is None:
            missing.append(sheet)
            continue
        write_vtf(out / "materials/vgui/steve" / f"{sheet}.vtf", [img], clamp=True)
        write_vmt(out / "materials/vgui/steve" / f"{sheet}.vmt", "UnlitGeneric", {
            "$basetexture": f"vgui/steve/{sheet}", "$translucent": "1", "$vertexcolor": "1",
            "$vertexalpha": "1", "$ignorez": "1", "$nocull": "1",
        })
        manifest["files"].append(f"materials/vgui/steve/{sheet}.vtf")
        log(f"  {sheet:<18} 256x256 HUD sheet")
    # Minecraft's font (font/ascii.png, 16x16 cells) and each glyph's advance, as TextureGlyphProvider
    # computes it: the rightmost column with any alpha, + 1; a space advances 4 (Font.SPACE_INFO).
    font = read_png(jar, "textures/font/ascii.png")
    if font is None:
        missing.append("font/ascii")
    else:
        font = font.convert("RGBA")
        cw, ch = font.width // 16, font.height // 16
        advances = []
        for c in range(256):
            x0, y0 = (c % 16) * cw, (c // 16) * ch
            w = 0
            for x in range(cw - 1, -1, -1):
                if any(font.getpixel((x0 + x, y0 + y))[3] for y in range(ch)):
                    w = x + 1
                    break
            advances.append(4 if c == 32 else round(w * 8 / cw) + 1)
        # The HUD draws exact 8x8 cells, so space them 16 apart on a 256x256 sheet: a transparent gutter
        # keeps point sampling from picking up the neighbouring glyph at a cell's edge.
        spaced = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
        for c in range(256):
            spaced.paste(font.crop(((c % 16) * cw, (c // 16) * ch, (c % 16 + 1) * cw, (c // 16 + 1) * ch)).resize((8, 8), Image.NEAREST),
                         ((c % 16) * 16, (c // 16) * 16))
        write_vtf(out / "materials/vgui/steve/font_ascii.vtf", [spaced], clamp=True)
        write_vmt(out / "materials/vgui/steve/font_ascii.vmt", "UnlitGeneric", {
            "$basetexture": "vgui/steve/font_ascii", "$translucent": "1", "$vertexcolor": "1",
            "$vertexalpha": "1", "$ignorez": "1", "$nocull": "1",
        })
        widths_path = out / "scripts/steve_font_widths.txt"
        widths_path.write_text(" ".join(map(str, advances)) + chr(10), encoding="utf-8")
        manifest["files"] += ["materials/vgui/steve/font_ascii.vtf", "scripts/steve_font_widths.txt"]
        log(f"  font               {font.width}x{font.height} ascii.png and glyph widths")
    # Steve's class icons: an isometric render of his skin facing down-left (tools/render_steve_iso.py).
    # BLU uses the stock skin and RED the recoloured one (tools/recolor_team_assets.py). The scoreboard
    # icon is a diamond pickaxe.
    skin = read_png(jar, "textures/entity/steve.png") or read_png(jar, "textures/entity/player/wide/steve.png")
    if skin is not None:
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from render_steve_iso import render_iso, fit, top_crop
        from recolor_team_assets import recolor, steve_red
        skin = skin.convert("RGBA")
        renders = {"blu": render_iso(skin, 8), "red": render_iso(recolor(skin, steve_red), 8)}
        def tint(img):
            grey = img.convert("LA").convert("RGBA")
            return Image.merge("RGBA", tuple(c.point(lambda v: v * 6 // 10) for c in grey.split()[:3]) + (img.split()[3],))
        def write_icon(rel, img):
            """Write materials/<rel>.vtf/.vmt (a vgui sprite) from an RGBA image."""
            write_vtf(out / "materials" / f"{rel}.vtf", [img], clamp=True)
            write_vmt(out / "materials" / f"{rel}.vmt", "UnlitGeneric", {
                "$basetexture": rel, "$translucent": "1", "$vertexcolor": "1",
                "$vertexalpha": "1", "$ignorez": "1", "$nocull": "1"})
            manifest["files"].append(f"materials/{rel}.vtf")
        for team, render in renders.items():
            # Class select (50x100 buttons) and the in-game HUD class image (a 75x75 square panel).
            sel = fit(render, (64, 128), bottom=True, fill=0.68)  # the stock class art leaves ~30% more margin; Engineer-height
            write_icon(f"vgui/class_sel_sm_steve_{team}", sel)
            if team == "blu":
                write_icon("vgui/class_sel_sm_steve_inactive", tint(sel))
            write_icon(f"vgui/class_hud_steve_{team}", fit(render, (128, 128), fill=0.95))
            # Title screen: the client renders this skin itself, like an account skin (c_steve_title_skin.cpp).
            title_skin = out / f"materials/vgui/steve/title_skin_{team}.png"
            title_skin.parent.mkdir(parents=True, exist_ok=True)
            (skin if team == "blu" else recolor(skin, steve_red)).save(title_skin)
            manifest["files"].append(f"materials/vgui/steve/title_skin_{team}.png")
            # Top-bar / spectator player panels: head and shoulders filling the frame like class_portraits/scout;
            # the panel paints the team background behind it, so keep this transparent. _d is the dead tint.
            bust = fit(top_crop(render), (128, 128), fill=1.0)
            write_icon(f"vgui/class_portraits/steve_{team}", bust)
            write_icon(f"vgui/class_portraits/steve_{team}_d", tint(bust))
            # Scoreboard / top-bar icons: 64x64 stock and 128x128 alt, alive and dead. RED is the "_red" set.
            suffix = "" if team == "blu" else "_red"
            top = read_png(jar, "textures/item/diamond_pickaxe.png").convert("RGBA")  # Steve's scoreboard icon
            for rel, size in (("hud/leaderboard_class_steve", 64), ("vgui/class_icons/class_icon_orange_steve", 128)):
                icon = fit(top, (size, size), fill=0.92)
                write_icon(f"{rel}{suffix}", icon)
                write_icon(f"{rel}{suffix}_d", tint(icon))
        log("  steve class icons  isometric render (class select, HUD, scoreboard) x BLU/RED")
        # The class-select model panel's RED skin (the in-world skin is the stock BLU one).
        red_skin = recolor(skin, steve_red)
        write_vtf(out / "materials/steve/blocks/steve_red.vtf", [red_skin])
        write_vmt(out / "materials/steve/blocks/steve_red.vmt", "UnlitGeneric", {
            "$basetexture": "steve/blocks/steve_red", "$vertexcolor": "1", "$alphatest": "1", "$nocull": "1"})
        manifest["files"].append("materials/steve/blocks/steve_red.vtf")
    # The white wireframe minecart shown over a rail (like the Engineer's blueprints).
    write_vmt(out / "materials/steve/ghost.vmt", "UnlitGeneric", {
        "$basetexture": "vgui/white", "$wireframe": "1", "$color": "[1 1 1]", "$additive": "1", "$ignorez": "0"})
    # The placement preview's translucent outline (c_steve_grid.cpp). Written here, not kept by hand under
    # game/mod_tf: that folder is git-ignored and the release packager ships only tracked files.
    write_vmt(out / "materials/steve/place_ghost.vmt", "UnlitGeneric", {
        "$basetexture": "vgui/white", "$color": "[1 1 1]", "$alpha": "0.35", "$translucent": "1", "$nocull": "1"})
    # A mob's white overlay (the creeper's flash, CreeperRenderer.getOverlayColor): its quads drawn again in
    # white, the vertex alpha the overlay's strength.
    write_vmt(out / "materials/steve/mob_flash.vmt", "UnlitGeneric", {
        "$basetexture": "vgui/white", "$translucent": "1", "$vertexcolor": "1", "$vertexalpha": "1", "$nocull": "1"})
    if missing:
        log(f"  WARNING: not found in this version: {', '.join(missing)}")
    manifest["missing"] = missing


# --------------------------------------------------------------------------
# Sounds


def extract_sounds(source: Source, out: Path, manifest: dict) -> None:
    log("Sounds:")
    # STEVE_FFMPEG: the importer exe's bundled ffmpeg, so players don't need one on PATH.
    ffmpeg = os.environ.get("STEVE_FFMPEG") or shutil.which("ffmpeg")
    if not ffmpeg:
        log("  ffmpeg not found on PATH; skipping sounds (install ffmpeg or pass --no-sounds)")
        return
    try:
        objects = source.asset_index()["objects"]
    except FileNotFoundError as e:
        log(f"  {e}; skipping sounds")
        return
    sounds_json_entry = objects.get("minecraft/sounds.json")
    if not sounds_json_entry:
        log("  no sounds.json in this version's asset index; skipping sounds")
        return
    events = json.loads(source.asset_object(sounds_json_entry["hash"]))

    script = ["// Generated by extract_minecraft_assets.py from Minecraft "
              f"{source.version}. Pitch and volume are averaged from Minecraft's sounds.json;\n"
              "// events Minecraft plays at a code-set pitch (e.g. plate clicks) set it when played.\n\n"]
    converted: dict[str, str] = {}
    with tempfile.TemporaryDirectory() as tmp:
        for event in SOUND_EVENTS:
            spec = events.get(event)
            if not spec:
                log(f"  {event}: not in this version")
                continue
            entries = []
            for s in spec.get("sounds", []):
                if isinstance(s, str):
                    s = {"name": s}
                if s.get("type") == "event":
                    continue  # references another event; not needed here
                name = s["name"]
                key = f"minecraft/sounds/{name}.ogg"
                obj = objects.get(key)
                if not obj:
                    continue
                wav_rel = f"steve/{name}.wav"
                if name not in converted:
                    ogg = Path(tmp) / f"{obj['hash']}.ogg"
                    ogg.write_bytes(source.asset_object(obj["hash"]))
                    wav = out / "sound" / wav_rel
                    wav.parent.mkdir(parents=True, exist_ok=True)
                    # Source wants 16-bit PCM WAV at 44.1 kHz (or 22.05).
                    subprocess.run([ffmpeg, "-y", "-loglevel", "error", "-i", str(ogg), "-ac", "1",
                                    "-ar", "44100", "-sample_fmt", "s16", str(wav)], check=True,
                                   creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))  # no console flashing from the windowless importer
                    if event.startswith("block."):
                        peak_normalize(ffmpeg, wav, BLOCK_SOUND_PEAK_DB)  # Minecraft's block sounds are recorded quietly; Source can't boost them
                    converted[name] = wav_rel
                    manifest["files"].append(f"sound/{wav_rel}")
                entries.append((wav_rel, float(s.get("volume", 1.0)), float(s.get("pitch", 1.0))))
            if not entries:
                continue
            volume = sum(e[1] for e in entries) / len(entries)
            pitch = round(100 * sum(e[2] for e in entries) / len(entries))
            # The wither's spawn and death sounds are a map-wide warning to the enemy team (steve_mob_server.cpp WitherTick), and the goat horn carries 256 blocks.
            warn = event in ("entity.wither.spawn", "entity.wither.death") or event.startswith("item.goat_horn.")
            level = "SNDLVL_NONE" if warn else "SNDLVL_80dB"
            chan = "CHAN_AUTO" if warn else "CHAN_STATIC"  # a static channel may not play map-wide
            script.append(f'"Steve.{event}"\n{{\n\t"channel" "{chan}"\n\t"volume" "{volume:.2f}"\n'
                          f'\t"soundlevel" "{level}"\n\t"pitch" "{pitch}"\n')
            if len(entries) == 1:
                script.append(f'\t"wave" "{entries[0][0]}"\n}}\n\n')
            else:
                # sounds.json may list one file several times at different pitches.
                waves = "".join(f'\t\t"wave" "{w}"\n' for w in dict.fromkeys(e[0] for e in entries))
                script.append(f'\t"rndwave"\n\t{{\n{waves}\t}}\n}}\n\n')
            log(f"  {event:<40} {len(entries)} file(s)")
    (out / "scripts").mkdir(parents=True, exist_ok=True)
    (out / "scripts" / "game_sounds_steve.txt").write_text("".join(script), encoding="utf-8")
    manifest["files"].append("scripts/game_sounds_steve.txt")


# --------------------------------------------------------------------------


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parent.parent / "source-sdk-2013/game/mod_tf",
                    help="folder to write materials/, sound/, scripts/ into (default: the mod folder, source-sdk-2013/game/mod_tf)")
    ap.add_argument("--version", default=DEFAULT_VERSION, help=f"Minecraft version (default {DEFAULT_VERSION})")
    ap.add_argument("--minecraft-dir", type=Path, default=None, help="Minecraft folder (default: the launcher's)")
    ap.add_argument("--jar", type=Path, default=None, help="use this client jar instead of the installed one")
    ap.add_argument("--download", action="store_true", help="sign in with Microsoft and download from Mojang")
    ap.add_argument("--client-id", default=os.environ.get("STEVE_MSA_CLIENT_ID"),
                    help="Azure app id for --download (or STEVE_MSA_CLIENT_ID)")
    ap.add_argument("--cache", type=Path, default=None, help="download cache (default <out>/.minecraft_cache)")
    ap.add_argument("--tf2-dir", type=Path, default=None, help="Team Fortress 2 folder, for the class menu's wider Defense tab (default: found through Steam)")
    ap.add_argument("--no-sounds", action="store_true", help="textures only")
    args = ap.parse_args(argv)

    out: Path = args.out
    out.mkdir(parents=True, exist_ok=True)
    if args.download:
        if not args.client_id:
            ap.error("--download needs --client-id (or STEVE_MSA_CLIENT_ID); see the notes at the top of this file")
        source: Source = DownloadSource(args.version, args.client_id, args.cache or out / ".minecraft_cache")
    else:
        source = LocalSource(args.minecraft_dir or default_minecraft_dir(), args.version, args.jar)

    log(f"Extracting Steve's assets from Minecraft {source.version}")
    manifest = {"minecraft_version": source.version, "source": "download" if args.download else "local",
                "files": []}
    with source.jar() as jar:
        extract_textures(jar, out, manifest)
    if not args.no_sounds:
        extract_sounds(source, out, manifest)
    # The class select menu's Defense tab, widened for Steve (made from your own TF2 files; see the script).
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from patch_class_menu import patch as widen_defense_tab
    if widen_defense_tab(out, args.tf2_dir):
        manifest["files"].append("models/vgui/ui_class01.vvd")
    (out / "steve_assets_manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    log(f"Done: {len(manifest['files'])} files in {out}")
    log("These are Mojang's assets for your own use; don't commit or redistribute them.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
