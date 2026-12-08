#!/usr/bin/env python3
"""Regenerate block_defaults.json: each block's default state properties.

26.3 chunks store a block's default state as just its name (BlockState.CODEC), so the
exporter needs the defaults. They live in game code, so this runs Mojang's data
generator (net.minecraft.data.Main --reports) from the Launcher's own jar, libraries
and Java runtime, and keeps only the defaults.

    python gen_block_defaults.py [--version 26.3] [--java <java 25 executable>]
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

with tempfile.TemporaryDirectory() as tmp:
    subprocess.run([java, "-cp", os.pathsep.join(cp), "net.minecraft.data.Main", "--reports", "--output", tmp], cwd=tmp, check=True)
    blocks = json.loads((Path(tmp) / "reports/blocks.json").read_text())

defaults = {}
for name, b in blocks.items():
    for s in b["states"]:
        if s.get("default") and s.get("properties"):
            defaults[name.removeprefix("minecraft:")] = s["properties"]
out = Path(__file__).with_name("block_defaults.json")
out.write_text(json.dumps(defaults, sort_keys=True, separators=(",", ":")) + "\n")
print(f"{out}: {len(defaults)} blocks")
