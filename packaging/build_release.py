#!/usr/bin/env python3
"""Build the full release zip: dist/tf2_steve-v<version>.zip containing one tf2_steve/ folder.

Players extract it into <Steam>/steamapps/sourcemods/ (see UPDATING.txt). The zip holds only this project's own
files: what git tracks under source-sdk-2013/game/mod_tf, the two built DLLs and the frozen importer. Mojang's
art and sounds are never in it; the player's first start runs the importer (bin/minecraft_import) which
extracts them from their own Minecraft into tf2_steve/custom/minecraft/.

  python packaging/build_release.py --version 0.1.0 --importer dist/minecraft_import
"""
from __future__ import annotations

import argparse
import fnmatch
import json
import shutil
import subprocess
import sys
import zipfile
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SDK = ROOT / "source-sdk-2013"
MOD = SDK / "game" / "mod_tf"
NAME = "tf2_steve"

# Tracked in git for development but made on the player's machine by the importer (or not ours to ship).
EXCLUDE = [
    "materials/steve/*", "materials/vgui/steve/*", "sound/steve/*", "scripts/game_sounds_steve.txt",
    "scripts/steve_font_widths.txt", "scripts/steve_sprite_masks.txt",  # derived from Mojang's font and sprites
    "materials/vgui/class_portraits/steve_*",  # rendered from Mojang's skin by the extractor
    "custom/*", "minecraft_import/*",
]
# Never touched by an update (see tf2_steve_files.txt): the player's own and imported files.
KEEP = ["*.log", "*.dmp", "*.tmp", "*.cache", "custom/*", "minecraft_import/*", "minecraft_skins/*", "cfg/config.cfg",
        "cfg/user.scr"]
# Per platform: where the built binaries are, what the importer exe is called, and the server start-script extension.
PLATFORMS = {
    "windows": {"bin": "x64", "ext": "dll", "importer": "minecraft_import.exe", "script": ".bat"},
    "linux": {"bin": "linux64", "ext": "so", "importer": "minecraft_import", "script": ".sh"},
}
EXEC = 0o755 << 16  # zip external_attr: unix mode, so unzip keeps the importer and start scripts executable


def add(z: zipfile.ZipFile, src: Path, arcname: str, executable: bool = False) -> None:
    info = zipfile.ZipInfo.from_file(src, arcname)
    if executable:
        info.external_attr = EXEC
    z.writestr(info, src.read_bytes(), zipfile.ZIP_DEFLATED, 9)


def tracked_files() -> list[str]:
    out = subprocess.run(["git", "-C", str(SDK), "ls-files", "game/mod_tf"], check=True, capture_output=True,
                         text=True).stdout
    rels = [line[len("game/mod_tf/"):] for line in out.splitlines()]
    return [r for r in rels if not any(fnmatch.fnmatch(r, p) for p in EXCLUDE)]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", required=True)
    ap.add_argument("--importer", required=True, type=Path, help="folder with the frozen minecraft_import.exe")
    ap.add_argument("--out", type=Path, default=ROOT / "dist")
    ap.add_argument("--platform", choices=PLATFORMS, default="windows")
    ap.add_argument("--previous", type=Path, help="the previous release's full zip: also write a patch zip of what changed")
    args = ap.parse_args()
    plat = PLATFORMS[args.platform]
    binrel = f"bin/{plat['bin']}"
    dlls = [f"client.{plat['ext']}", f"server.{plat['ext']}"]

    stage = args.out / "stage" / NAME
    shutil.rmtree(args.out / "stage", ignore_errors=True)
    stage.mkdir(parents=True)

    files = tracked_files()
    for rel in files:
        dst = stage / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(MOD / rel, dst)
    for dll in dlls:  # build outputs are gitignored, so they are added by name
        src = MOD / binrel / dll
        if not src.is_file():
            sys.exit(f"missing {src}: run tools/build_client.ps1 and tools/build_server.ps1 (or tools/build_linux.sh) first")
        (stage / binrel).mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, stage / binrel / dll)
    if not (args.importer / plat["importer"]).is_file():
        sys.exit(f"missing {args.importer / plat['importer']}")
    shutil.copytree(args.importer, stage / "bin" / "minecraft_import")
    shutil.copy2(ROOT / "packaging" / "UPDATING.txt", stage / "UPDATING.txt")

    # Guard: nothing the extractor makes may be in the zip, whatever git tracks.
    produced = MOD / "custom" / "minecraft" / "steve_assets_manifest.json"
    for m in (produced, MOD / "steve_assets_manifest.json"):
        if m.is_file():
            bad = set(json.loads(m.read_text(encoding="utf-8"))["files"]) & {
                p.relative_to(stage).as_posix() for p in stage.rglob("*") if p.is_file()}
            if bad:
                sys.exit("extracted Minecraft assets are in the release: " + ", ".join(sorted(bad)[:5]))

    lines = [f"# {NAME} {args.version}: every file this version ships (packaging/build_release.py). Don't edit.",
             f"version {args.version}"] + [f"keep {k}" for k in KEEP]
    for p in sorted(stage.rglob("*")):
        if p.is_file():
            rel = p.relative_to(stage).as_posix()
            lines.append(f"file {zlib.crc32(p.read_bytes()) & 0xFFFFFFFF:08x} {p.stat().st_size} {rel}")
    (stage / f"{NAME}_files.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")

    zpath = args.out / f"{NAME}-v{args.version}-{args.platform}.zip"
    exec_rel = f"bin/minecraft_import/{plat['importer']}"
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for p in sorted(stage.rglob("*")):
            if p.is_file():
                rel = p.relative_to(stage).as_posix()
                # the bundled ffmpeg too: without +x imageio_ffmpeg skips it, and the host's ffmpeg isn't visible in Steam's container
                add(z, p, f"{NAME}/{rel}", rel == exec_rel or "/imageio_ffmpeg/binaries/ffmpeg-" in rel)
    print(f"{zpath}: {len(lines) - 2 - len(KEEP)} files, {zpath.stat().st_size / 1e6:.1f} MB")

    if args.previous:
        with zipfile.ZipFile(args.previous) as old:
            prev = {l.split(" ", 3)[3]: l.split(" ", 3)[1] for l in
                    old.read(f"{NAME}/{NAME}_files.txt").decode("utf-8").splitlines() if l.startswith("file ")}
            pver = next(l.split()[1] for l in old.read(f"{NAME}/{NAME}_files.txt").decode("utf-8").splitlines()
                        if l.startswith("version "))
        # Same layout as the full zip, only the files whose CRC changed (or are new) plus the manifest.
        ppath = args.out / f"{NAME}_patch-v{pver}-to-v{args.version}-{args.platform}.zip"
        n = 0
        with zipfile.ZipFile(ppath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for l in lines:
                if not l.startswith("file "):
                    continue
                _, crc, _, rel = l.split(" ", 3)
                if prev.get(rel) != crc or rel == "UPDATING.txt":
                    add(z, stage / rel, f"{NAME}/{rel}", rel == exec_rel or "/imageio_ffmpeg/binaries/ffmpeg-" in rel)
                    n += 1
            add(z, stage / f"{NAME}_files.txt", f"{NAME}/{NAME}_files.txt")
        print(f"{ppath}: {n} changed files, {ppath.stat().st_size / 1e6:.1f} MB")

    # The dedicated server: a SteamCMD server has no Steam client, so |appid_N| in gameinfo.txt can't resolve. It finds
    # TF2 at ../../tf2/tf and the SDK through |all_source_engine_paths| (sdk\ and tf2\ side by side).
    gameinfo = (MOD / "gameinfo.txt").read_text(encoding="utf-8")
    gameinfo = gameinfo.replace("|appid_440|tf", "|gameinfo_path|../../tf2/tf").replace("|appid_243750|", "|all_source_engine_paths|")
    # Where each packaging/server file goes: the start scripts and README beside srcds, the cfgs in the mod.
    in_mod = {"server.cfg.default": "cfg/server.cfg.default", "mapcycle.txt.default": "cfg/mapcycle.txt.default"}
    spath = args.out / f"{NAME}_server-v{args.version}-{args.platform}.zip"
    with zipfile.ZipFile(spath, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for rel in files:
            if rel != "gameinfo.txt":
                z.write(stage / rel, f"{NAME}/{rel}")
        z.writestr(f"{NAME}/gameinfo.txt", gameinfo)
        z.write(stage / binrel / dlls[1], f"{NAME}/{binrel}/{dlls[1]}")
        z.writestr(f"{NAME}/{NAME}_server_version.txt", args.version + chr(10))
        for f in sorted((ROOT / "packaging" / "server").iterdir()):
            # the start script and its settings default are per platform; the rest is shared
            other = ".sh" if plat["script"] == ".bat" else ".bat"
            if f.name.startswith("start_") and (f.name.endswith(other) or f.name.endswith(other + ".default")):
                continue
            add(z, f, in_mod[f.name].join([f"{NAME}/", ""]) if f.name in in_mod else f.name, f.suffix == ".sh")
    print(f"{spath}: {spath.stat().st_size / 1e6:.1f} MB")
    return 0


if __name__ == "__main__":
    sys.exit(main())
