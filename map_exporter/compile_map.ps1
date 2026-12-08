# Compiles an exported map with TF2's tools and installs it into a mod's custom folder.
#
#   compile_map.ps1 -Out <the --out folder> -Name <map name> -Mod <mod folder, e.g. source-sdk-2013/game/mod_tf>
#
# Runs vbsp, vvis -fast and vrad -fast -noextra (quick). With -Final it runs vvis and vrad at full quality (vrad -final
# -StaticPropLighting: centred samples, supersampling, baked leaf lighting), which takes much longer;
# then copies the bsp and the exported materials and models to <Mod>/custom/<Name>/.
param(
    [Parameter(Mandatory)] [string]$Out,
    [Parameter(Mandatory)] [string]$Name,
    [Parameter(Mandatory)] [string]$Mod,
    [switch]$Final,
    [string]$Tf2 = "${env:ProgramFiles(x86)}\Steam\steamapps\common\Team Fortress 2"
)
$ErrorActionPreference = "Stop"
$Out = (Resolve-Path $Out).Path
$maps = Join-Path $Out "mapsrc"
$vvis = if ($Final) { @() } else { @("-fast") }
$vrad = if ($Final) { @("-final", "-StaticPropLighting") } else { @("-fast", "-noextra") }
foreach ($step in @(@("vbsp", @()), @("vvis", $vvis), @("vrad", $vrad))) {
    $exe = Join-Path $Tf2 "bin\$($step[0]).exe"
    $target = if ($step[0] -eq "vbsp") { "$Name.vmf" } else { $Name }
    Write-Host "== $($step[0])"
    Push-Location $maps
    & $exe @($step[1]) -game $Out $target | Select-Object -Last 3
    Pop-Location
    if ($LASTEXITCODE -ne 0) { throw "$($step[0]) failed" }
}
$dest = Join-Path $Mod "custom\$Name"
Remove-Item $dest -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force (Join-Path $dest "maps") | Out-Null
Copy-Item (Join-Path $maps "$Name.bsp") (Join-Path $dest "maps")
foreach ($d in "materials", "models") {
    if (Test-Path (Join-Path $Out $d)) { Copy-Item (Join-Path $Out $d) $dest -Recurse }
}
Write-Host "Installed to $dest. Start the game with +map $Name"
