# Builds the distributable zip locally, the same steps as .github/workflows/release.yml:
# client and server DLLs, the frozen Minecraft importer, then packaging/build_release.py.
#   tools/build_release.ps1 -Version 0.1.0
# Output: dist/tf2_steve-v<Version>-windows.zip (the Linux zip: tools/build_linux.sh, then build_release.py --platform linux). Close TF2 first (the DLL copy fails while it runs).
# -SkipBuild reuses the DLLs already in game/mod_tf/bin/x64; -SkipFreeze reuses dist/minecraft_import.
param([Parameter(Mandatory)][string]$Version, [switch]$SkipBuild, [switch]$SkipFreeze)
$ErrorActionPreference = "Stop"
$root = Resolve-Path (Join-Path $PSScriptRoot "..")
Set-Location $root

if (-not $SkipBuild) {
    & "$PSScriptRoot\build_client.ps1"; if ($LASTEXITCODE) { throw "client build failed" }
    & "$PSScriptRoot\build_server.ps1"; if ($LASTEXITCODE) { throw "server build failed" }
}
if (-not $SkipFreeze) {
    python -m pip install --quiet pillow numpy pyinstaller imageio-ffmpeg; if ($LASTEXITCODE) { throw "pip failed" }
    pyinstaller --noconfirm --onedir --noconsole --name minecraft_import --paths tools --collect-all imageio_ffmpeg `
        --workpath build/pyinstaller --specpath build --distpath dist tools/minecraft_import.py
    if ($LASTEXITCODE) { throw "pyinstaller failed" }
}
python packaging/build_release.py --version $Version --importer dist/minecraft_import
exit $LASTEXITCODE
