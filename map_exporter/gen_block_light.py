#!/usr/bin/env python3
"""Regenerate block_light.json: the light each block state emits (0-15), from the game's own code.

Runs LightDump.java (single-file source launch) against the Launcher's jar, libraries and Java
runtime, the same way gen_block_defaults.py does. Only properties that change a block's light
level are listed, and only states that emit.

    python gen_block_light.py [--version 26.3] [--java <java 25 executable>]
"""
import argparse, glob, json, os, subprocess, sys, tempfile
from pathlib import Path

ap = argparse.ArgumentParser()
ap.add_argument("--version", default="26.3")
ap.add_argument("--java")
args = ap.parse_args()

mc = Path(os.environ["APPDATA"]) / ".minecraft"
vdir = mc / "versions" / args.version
meta = json.loads((vdir / f"{args.version}.json").read_text())
java = args.java
if not java:
    comp = meta["javaVersion"]["component"]
    hits = glob.glob(str(Path(os.environ["LOCALAPPDATA"]) / "Packages/Microsoft.4297127D64EC6_*/LocalCache/Local/runtime" / comp / "*" / comp / "bin/java.exe"))
    hits += glob.glob(str(mc / "runtime" / comp / "*" / comp / "bin/java.exe"))
    if not hits:
        sys.exit(f"no {comp} runtime found; pass --java")
    java = hits[0]

cp = []
for lib in meta["libraries"]:
    art = lib.get("downloads", {}).get("artifact")
    rules = lib.get("rules")
    if not art or (rules and not any(r["action"] == "allow" and r.get("os", {}).get("name") in (None, "windows") for r in rules)):
        continue
    p = mc / "libraries" / art["path"]
    if p.exists():
        cp.append(str(p))
cp.append(str(vdir / f"{args.version}.jar"))

here = Path(__file__).parent
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp) / "light.json"
    subprocess.run([java, "-cp", os.pathsep.join(cp), str(here / "LightDump.java"), str(out)], cwd=tmp, check=True)
    light = json.loads(out.read_text())

dest = here / "block_light.json"
dest.write_text(json.dumps(light, sort_keys=True, separators=(",", ":")) + "\n")
print(f"{dest}: {len(light)} blocks")
