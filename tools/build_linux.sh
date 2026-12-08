#!/bin/bash
# Builds the Linux client.so and server.so (source-sdk-2013/game/mod_tf/bin/linux64) in Valve's Steam Runtime
# "sniper" container, like src/buildallprojects, but mounts the whole repo so $SRCDIR/../../steve_core resolves.
#   tools/build_linux.sh            build the .so files (release)
#   tools/build_linux.sh freeze     freeze the Minecraft importer into dist/minecraft_import_linux
# Needs podman (or CONTAINER=docker, e.g. Docker Desktop on Windows). No TTY needed, so it runs in CI.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
image=registry.gitlab.steamos.cloud/steamrt/sniper/sdk:latest
user=()
[[ "$(uname -s)" == Linux ]] && user=(--user "$(id -u):$(id -g)")
# rootless podman maps --user to an unrelated subuid, so the checkout is unwritable without keep-id (as src/sdk_container does)
[[ "${CONTAINER:-podman}" == podman ]] && user+=(--userns=keep-id)
run() { MSYS_NO_PATHCONV=1 "${CONTAINER:-podman}" run --rm "${user[@]}" -e HOME=/tmp -v "$root:/repo" -w "$1" "$image" bash -c "$2"; }

if [[ "${1:-}" == freeze ]]; then
    # Valve's image has no python3-venv; bullseye's glibc is older than any distro the game runs on, so the binary runs everywhere.
    image=python:3.12-bullseye
    run /repo 'pip install --user --quiet pillow numpy pyinstaller imageio-ffmpeg &&
        python -m PyInstaller --noconfirm --onedir --noconsole --name minecraft_import --paths tools --collect-all imageio_ffmpeg             --workpath /tmp/pyi --specpath /tmp/pyi --distpath /tmp/dist tools/minecraft_import.py &&
        rm -rf dist/minecraft_import_linux && mkdir -p dist && cp -rL /tmp/dist/minecraft_import dist/minecraft_import_linux'
    exit
fi

sln=_vpc_/ninja/sdk_everything_release
run /repo/source-sdk-2013/src "export VPC_NINJA_BUILD_MODE=release &&
    devtools/bin/vpc /tf /linux64 /ninja /define:SOURCESDK +everything /mksln $sln &&
    ninja -f $sln.ninja -j\$(nproc) &&
    strip --strip-unneeded ../game/mod_tf/bin/linux64/client.so ../game/mod_tf/bin/linux64/server.so"  # -g makes them ~400 MB each
