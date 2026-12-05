#!/usr/bin/env python3
"""First-run importer for the tf2_steve mod: the game runs this (frozen to bin/minecraft_import/minecraft_import.exe).

It extracts the player's own Minecraft assets (and the team recolours, which the extractor makes) into
<mod>/custom/minecraft/ and reports progress in <mod>/minecraft_import/, the way TF2 Realms' importers do:

  status.txt    state (running|done|failed), progress 0..1, message, detail: polled by the first-run screen
  import.log    timestamped log, appended to on every run
  relaunch.txt  the game exe, the full relaunch command and the SDK folder, so the game can restart itself

Usage:  minecraft_import --mod <tf2_steve folder> --sdk <Source SDK Base 2013 Multiplayer folder>
                         [--minecraft-dir <.minecraft>] [--version <x.y.z>] [--jar <client jar>]

With no --version it tries every installed release from 1.12 up, newest first, and keeps the first one whose
assets are all found. If none is complete, the one with the fewest missing is used.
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
        return imageio_ffmpeg.get_ffmpeg_exe()
    except Exception:
        return None


def installed_versions(mc_dir: Path) -> list[str]:
    """Release versions 1.12+ with a jar in the launcher's folder (snapshots and modloader profiles are skipped), newest first."""
    vdir = mc_dir / "versions"
    key = lambda v: tuple(int(x) for x in v.split("."))
    found = [p.name for p in vdir.glob("*") if re.fullmatch(r"\d+\.\d+(\.\d+)?", p.name)
             and (p / f"{p.name}.jar").is_file()] if vdir.is_dir() else []
    return sorted((v for v in found if key(v) >= (1, 12)), key=key, reverse=True)


def attempt(version: str, out: Path, mc_dir: Path | None, jar: Path | None) -> tuple[list[str] | None, str]:
    """Extract one version into a clean `out`. Returns (assets it could not find, "") or (None, why it failed)."""
    shutil.rmtree(out, ignore_errors=True)  # no leftovers from a newer, half-working attempt
    ex = ["--out", str(out), "--version", version]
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
            return fail(status, f"No Minecraft: Java Edition 1.12 or newer found in {mc_dir}. Install it with the "
                                f"official launcher and start it once.", real_stdout)
    print("versions to try, newest first: " + ", ".join(versions))
    best: tuple[int, str] | None = None  # (assets missing, version) of the best incomplete attempt
    for v in versions:
        status.write(progress=0.0, message=f"Extracting from Minecraft {v}", detail="")
        print(f"== Minecraft {v}")
        missing, why = attempt(v, out, args.minecraft_dir, args.jar)
        if missing is None:
            print(f"Minecraft {v} failed: {why}")
        elif not missing:
            best = None
            break
        else:
            print(f"Minecraft {v} is missing {len(missing)} assets: {', '.join(missing)}")
            if best is None or len(missing) < best[0]:
                best = (len(missing), v)
    else:
        if best is None:
            return fail(status, "No installed Minecraft version could be imported. See minecraft_import/import.log.",
                        real_stdout)
    if best:  # no complete version: use the one with the fewest missing
        print(f"No version was complete; using Minecraft {best[1]}")
        status.write(message=f"Extracting from Minecraft {best[1]}")
        missing, why = attempt(best[1], out, args.minecraft_dir, args.jar)
        if missing is None:
            return fail(status, why, real_stdout)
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
