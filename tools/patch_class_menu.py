"""Widen the class select menu's Defense tab so Steve fits in it, the way TF2 Realms widens a tab for its extra classes.

The tab frames are geometry in TF2's models/vgui/UI_class01.mdl (one textured quad per tab), so the only way to
resize one is to move its vertices. This reads the model's vertex file (.vvd) from your own TF2 install, moves the
Defense tab's right edge out, and writes the result into the mod folder, where it overrides the stock file.
Nothing from TF2 is stored in the repository; the file is generated on your machine.

Usage: python patch_class_menu.py [--out <mod folder>] [--tf2-dir <Team Fortress 2 folder>]
"""
from __future__ import annotations

import argparse
import os
import re
import struct
import sys
from pathlib import Path

MODEL = "models/vgui/ui_class01.vvd"
WIDEN = 3.3                # model units: about one class button less a margin (the Defense tab is 23.5 wide)
TAB_RIGHT, TOLERANCE = 5.5, 0.15   # x of the Defense tab's right edge, and of every vertex sharing it
SHIFT_FROM, SHIFT_TO = 11.5, 47.5   # the Support and Random tabs and the gaps around them move over by WIDEN too
PLANE_Y = 2.8              # the tab quads and the bar tiles around them lie in this plane
SHIFTED = 28          # how many vertices that is, to check the model is the one this was written for
TAB_VERTS = 115            # vertices 0..114 use the class_select material; the rest are the board and the floor


def find_tf2_dir() -> Path | None:
    """The Team Fortress 2 folder: $TF2_DIR, else the Steam libraries."""
    cands = [os.environ.get("TF2_DIR")]
    steam = []
    if sys.platform == "win32":
        try:
            import winreg
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
                steam.append(winreg.QueryValueEx(k, "SteamPath")[0])
        except OSError:
            pass
        steam += [r"C:\Program Files (x86)\Steam", r"C:\Program Files\Steam"]
    else:
        home = Path.home()
        steam += [home / ".steam/steam", home / ".local/share/Steam", home / "Library/Application Support/Steam"]
    for s in steam:
        cands.append(Path(s) / "steamapps/common/Team Fortress 2")
        vdf = Path(s) / "steamapps/libraryfolders.vdf"
        if vdf.is_file():
            for lib in re.findall(r'"path"\s+"([^"]+)"', vdf.read_text(errors="replace")):
                cands.append(Path(lib.replace("\\\\", "\\")) / "steamapps/common/Team Fortress 2")
    for c in cands:
        if c and (Path(c) / "tf/tf2_misc_dir.vpk").is_file():
            return Path(c)
    return None


def read_vpk_file(dir_vpk: Path, wanted: str) -> bytes | None:
    """One file out of a Source VPK (v1/v2) by its path inside the archive."""
    def cstr(f):
        b = bytearray()
        while (c := f.read(1)) not in (b"\0", b""):
            b += c
        return b.decode("utf-8", "replace")
    base = str(dir_vpk)[: -len("_dir.vpk")]
    with open(dir_vpk, "rb") as f:
        sig, ver = struct.unpack("<II", f.read(8))
        if sig != 0x55AA1234:
            raise ValueError(f"{dir_vpk} is not a VPK")
        tree = struct.unpack("<I", f.read(4))[0]
        hdr = 12 if ver == 1 else 28
        f.seek(hdr)
        while ext := cstr(f):
            while d := cstr(f):
                while n := cstr(f):
                    _crc, pre, idx, off, ln = struct.unpack("<IHHII", f.read(16))
                    f.read(2)
                    pre_data = f.read(pre)
                    if (("" if d == " " else d + "/") + n + "." + ext).lower() != wanted:
                        continue
                    if idx == 0x7FFF:
                        pos = f.tell()
                        f.seek(hdr + tree + off)
                        body = f.read(ln)
                        f.seek(pos)
                    else:
                        with open("%s_%03d.vpk" % (base, idx), "rb") as a:
                            a.seek(off)
                            body = a.read(ln)
                    return pre_data + body
    return None


def widen_defense_tab(vvd: bytes) -> tuple[bytes, int, int]:
    """The .vvd with the Defense tab's right edge moved out by WIDEN and everything right of it moved over to keep
    the gaps; also how many vertices of each kind moved."""
    data = bytearray(vvd)
    nfix, _fix, vstart, _tan = struct.unpack_from("<4i", data, 48)
    if nfix:
        raise ValueError("model has LOD fixups; this patch expects none")
    moved = shifted = 0
    for i in range(min(TAB_VERTS, struct.unpack_from("<i", data, 16)[0])):
        o = vstart + i * 48 + 16   # mstudiovertex_t: 16 bytes of bone weights, then position
        x, y, z = struct.unpack_from("<3f", data, o)
        if abs(y - PLANE_Y) < 0.05 and abs(x - TAB_RIGHT) < TOLERANCE:
            struct.pack_into("<3f", data, o, x + WIDEN, y, z)
            moved += 1
        elif abs(y - PLANE_Y) < 0.05 and SHIFT_FROM < x < SHIFT_TO:
            struct.pack_into("<3f", data, o, x + WIDEN, y, z)
            shifted += 1
    return bytes(data), moved, shifted


def patch(out: Path, tf2_dir: Path | None = None) -> bool:
    tf2_dir = tf2_dir or find_tf2_dir()
    if not tf2_dir:
        print("class menu: Team Fortress 2 not found (set TF2_DIR or pass --tf2-dir); the Defense tab keeps its stock width")
        return False
    vvd = read_vpk_file(tf2_dir / "tf/tf2_misc_dir.vpk", MODEL)
    if vvd is None:
        print(f"class menu: {MODEL} not found in {tf2_dir}; the Defense tab keeps its stock width")
        return False
    new, moved, shifted = widen_defense_tab(vvd)
    if (moved, shifted) != (7, SHIFTED):   # the tab quad's two vertices plus five on the bar tiles that share its edge
        print(f"class menu: expected to move 7 + {SHIFTED} vertices but found {moved} + {shifted}; the model is not the one this was written for, so it was left alone")
        return False
    dest = out / MODEL
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(new)
    print(f"class menu: Defense tab widened by {WIDEN} units ({dest})")
    return True


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parent.parent / "source-sdk-2013/game/mod_tf")
    ap.add_argument("--tf2-dir", type=Path, default=None, help="Team Fortress 2 folder (default: found through Steam)")
    a = ap.parse_args()
    sys.exit(0 if patch(a.out, a.tf2_dir) else 1)
