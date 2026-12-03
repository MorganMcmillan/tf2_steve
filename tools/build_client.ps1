# Builds the client project directly (the solution has no Release x64 configuration).
param([string]$Configuration = "Release", [string]$Platform = "x64")
$ErrorActionPreference = "Stop"
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = & $vswhere -latest -requires Microsoft.Component.MSBuild -find "MSBuild\**\Bin\MSBuild.exe" | Select-Object -First 1
if (-not $msbuild) { throw "MSBuild not found" }
$proj = Join-Path $PSScriptRoot "..\source-sdk-2013\src\game\client\client_win64_tf.vcxproj"
& $msbuild $proj "/p:Configuration=$Configuration;Platform=$Platform" /m /v:minimal
exit $LASTEXITCODE
