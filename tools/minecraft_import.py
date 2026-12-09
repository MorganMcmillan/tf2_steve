#!/usr/bin/env python3
"""First-run importer for the tf2_steve mod: the game runs this (frozen to bin/minecraft_import/minecraft_import.exe).

It extracts the player's own Minecraft assets (and the team recolours, which the extractor makes) into
<mod>/custom/minecraft/ and reports progress in <mod>/minecraft_import/, the way TF2 Realms' importers do:

  status.txt    state (running|done|failed), progress 0..1, message, detail: polled by the first-run screen
  import.log    timestamped log, appended to on every run
  relaunch.txt  the game exe, the full relaunch command and the SDK folder, so the game can restart itself

Usage:  minecraft_import --mod <tf2_steve folder> --sdk <Source SDK Base 2013 Multiplayer folder>
                         [--minecraft-dir <.minecraft>] [--version <x.y.z>] [--jar <client jar>]

With no --version it tries every installed release from 1.14.4 up, newest first. The newest one that extracts is the
base; anything it lacks (textures Mojang moved or removed) is filled in from the next older versions, textures only,
until nothing is missing. Files from the newest version are never replaced.
Exit code 0 on success, 1 on failure (status.txt says why).
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import sys
import time
import traceback
from pathlib import Path

import extract_minecraft_assets as extractor


class Status:
    def __init__(self, folder: Path) -> None:
        self.folder = folder
        self.folder.mkdir(parents=True, exist_ok=True)
        self.state, self.progress, self.message, self.detail = "running", 0.0, "Starting", ""

    def write(self, **kw) -> None:
        for k, v in kw.items():
            setattr(self, k, v)
        text = f"state {self.state}\nprogress {self.progress:.4f}\nmessage {self.message}\ndetail {self.detail}\n"
        tmp = self.folder / "status.txt.tmp"
        tmp.write_text(text, encoding="utf-8")
        for _ in range(20):  # the game polls this: never leave it half-written
            try:
                os.replace(tmp, self.folder / "status.txt")
                return
            except PermissionError:  # Windows refuses while the game has status.txt open; retry
                time.sleep(0.02)
        (self.folder / "status.txt").write_text(text, encoding="utf-8")  # shortcut: not atomic, only if the game never lets go


class Tee:
    """The extractor prints with log(); send that to import.log and to the status detail line."""

    def __init__(self, folder: Path, status: Status, console) -> None:
        self.file = open(folder / "import.log", "a", encoding="utf-8")
        self.status, self.console = status, console

    def write(self, s: str) -> int:
        for line in s.splitlines():
            if not line.strip():
                continue
            self.file.write(f"{time.strftime('%H:%M:%S')} {line}\n")
            self.file.flush()
            # Textures run first, sounds second: coarse but honest progress.
            if line.strip() == "Sounds:":
                self.status.write(progress=0.5, message="Converting sounds")
            else:
                self.status.write(detail=line.strip()[:200])
        if self.console:
            self.console.write(s)
        return len(s)

    def flush(self) -> None:
        self.file.flush()


def find_ffmpeg() -> str | None:
    try:
        import imageio_ffmpeg  # bundled into the frozen exe; see packaging/build_release.py
        # imageio_ffmpeg refuses a binary without +x, and an extractor that drops unix modes (or a copy by Steam or
        # a file manager) leaves it that way; set it ourselves rather than trust the zip.
        for exe in (Path(imageio_ffmpeg.__file__).parent / "binaries").glob("ffmpeg-*"):
            try:
                exe.chmod(exe.stat().st_mode | 0o111)
            except OSError:
                pass  # read-only install: get_ffmpeg_exe below decides if it's usable
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        return None


MIN_VERSION = (1, 14, 4)  # the oldest Minecraft the mod supports; the Crafter's rules are ported from it
MIN_VERSION_STR = ".".join(map(str, MIN_VERSION))


def installed_versions(mc_dir: Path, minimum: tuple = MIN_VERSION) -> list[str]:
    """Release versions at or above `minimum` with a jar in the launcher's folder (snapshots and modloader profiles are skipped), newest first."""
    vdir = mc_dir / "versions"
    key = lambda v: tuple(int(x) for x in v.split("."))
    found = [p.name for p in vdir.glob("*") if re.fullmatch(r"\d+\.\d+(\.\d+)?", p.name)
             and (p / f"{p.name}.jar").is_file()] if vdir.is_dir() else []
    return sorted((v for v in found if key(v) >= minimum), key=key, reverse=True)


def attempt(version: str, out: Path, mc_dir: Path | None, jar: Path | None,
            textures_only: bool = False) -> tuple[list[str] | None, str]:
    """Extract one version into a clean `out`. Returns (assets it could not find, "") or (None, why it failed)."""
    shutil.rmtree(out, ignore_errors=True)  # no leftovers from a newer, half-working attempt
    ex = ["--out", str(out), "--version", version] + (["--no-sounds"] if textures_only else [])
    if mc_dir:
        ex += ["--minecraft-dir", str(mc_dir)]
    if jar:
        ex += ["--jar", str(jar)]
    try:
        code = extractor.main(ex)
        if code:
            return None, f"the extractor returned {code}"
        return json.loads((out / "steve_assets_manifest.json").read_text(encoding="utf-8")).get("missing", []), ""
    except SystemExit as e:  # the extractor calls sys.exit("message") on errors such as a missing jar
        return None, str(e.code) if e.code not in (None, 0) else "the extractor stopped"
    except Exception as e:
        traceback.print_exc()
        return None, f"{type(e).__name__}: {e}"


def merge_missing(src: Path, dst: Path) -> int:
    """Copy the files of `src` that `dst` lacks into it (never replacing one), and add them to its manifest."""
    n = 0
    for f in src.rglob("*"):
        rel = f.relative_to(src)
        if not f.is_file() or rel.name == "steve_assets_manifest.json" or rel.parts[0] == ".minecraft_cache":
            continue
        if not (dst / rel).exists():
            (dst / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(f, dst / rel)
            n += 1
    return n


def record_fill(out: Path, base: str, filled: dict[str, list[str]], still_missing: set[str]) -> None:
    """Make the manifest describe the merged result: what was filled from where, and what no version had."""
    path = out / "steve_assets_manifest.json"
    manifest = json.loads(path.read_text(encoding="utf-8"))
    manifest["files"] = sorted(p.relative_to(out).as_posix() for p in out.rglob("*")
                               if p.is_file() and p.name != path.name and p.relative_to(out).parts[0] != ".minecraft_cache")
    manifest["minecraft_version"] = base
    manifest["filled_from"] = filled
    manifest["missing"] = sorted(still_missing)
    path.write_text(json.dumps(manifest, indent=1), encoding="utf-8")


def write_relaunch(folder: Path, mod: Path, sdk: Path) -> None:
    exe = sdk / "hl2_win64.exe"
    cmd = f'"{exe}" "-game" "sourcetest" "-steam" "-game" "{mod}"'
    (folder / "relaunch.txt").write_text(f"{exe}\n{cmd}\n{str(sdk).lower()}\n", encoding="utf-8")


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--mod", required=True, type=Path)
    ap.add_argument("--sdk", required=True, type=Path)
    ap.add_argument("--minecraft-dir", type=Path, default=None)
    ap.add_argument("--jar", type=Path, default=None)
    ap.add_argument("--version", default=None, help="use only this version (default: try every installed one, newest first)")
    args = ap.parse_args(argv)

    folder = args.mod / "minecraft_import"
    status = Status(folder)
    status.write()
    real_stdout = sys.stdout
    sys.stdout = Tee(folder, status, real_stdout if sys.stdout else None)
    print(f"--- import {time.strftime('%Y-%m-%d %H:%M:%S')}: --mod {args.mod} --sdk {args.sdk}")
    ffmpeg = find_ffmpeg()
    if ffmpeg:
        os.environ["STEVE_FFMPEG"] = ffmpeg
    out = args.mod / "custom" / "minecraft"
    mc_dir = args.minecraft_dir or extractor.default_minecraft_dir()
    if args.version or args.jar:
        versions = [args.version or extractor.DEFAULT_VERSION]
    else:
        versions = installed_versions(mc_dir)
        if not versions:
            old = installed_versions(mc_dir, (0,))
            seen = f" Found only: {', '.join(old)}." if old else " No versions found there."
            return fail(status, f"Minecraft: Java Edition {MIN_VERSION_STR} or newer is required, looked in {mc_dir}.{seen} "
                                f"Install it with the official launcher and start it once. (Under Proton or Wine this "
                                f"is the Windows-side folder in the game's prefix, not ~/.minecraft.)", real_stdout)
    print("versions to try, newest first: " + ", ".join(versions))
    fill = folder / "fill"  # an older version's textures, copied into `out` where the base lacks the file
    base: str | None = None
    still_missing: set[str] = set()
    filled: dict[str, list[str]] = {}
    for v in versions:
        status.write(progress=0.0, message=f"Extracting from Minecraft {v}" if base is None else
                     f"Filling in missing textures from Minecraft {v}", detail="")
        print(f"== Minecraft {v}" + ("" if base is None else " (textures only, to fill in what is missing)"))
        missing, why = attempt(v, out if base is None else fill, args.minecraft_dir, args.jar, textures_only=base is not None)
        if missing is None:
            print(f"Minecraft {v} failed: {why}")
            continue
        if base is None:
            base, still_missing = v, set(missing)
            if missing:
                print(f"Minecraft {v} is missing {len(missing)} assets: {', '.join(missing)}")
        else:
            got = sorted(still_missing - set(missing))
            if got:
                copied = merge_missing(fill, out)
                filled[v] = got
                still_missing &= set(missing)
                print(f"Filled in {', '.join(got)} from Minecraft {v} ({copied} files)")
        if not still_missing:
            break
    shutil.rmtree(fill, ignore_errors=True)
    if base is None:
        return fail(status, "No installed Minecraft version could be imported. See minecraft_import/import.log.",
                    real_stdout)
    if filled or still_missing:
        record_fill(out, base, filled, still_missing)
    if still_missing:
        print(f"Still missing from every version: {', '.join(sorted(still_missing))}")
    write_relaunch(folder, args.mod, args.sdk)
    status.write(state="done", progress=1.0, message="Minecraft's assets are ready.", detail="")
    print("import OK")
    sys.stdout = real_stdout
    return 0


def fail(status: Status, why: str, real_stdout) -> int:
    print(f"FAILED: {why}")
    status.write(state="failed", message=why, detail="")
    sys.stdout = real_stdout
    return 1


if __name__ == "__main__":
    sys.exit(main())
