# Installs the development build of Great Lobby in the game, as an IM addon:
#   UNI2-IMAddonsGreatLobby  <- addonaddon.ini, binGreatLobby.dll, resourcegreat-lobby
#
# Usage:  powershell -ExecutionPolicy Bypass -File scriptsinstall-dev.ps1 [-GameDir "<game folder>"]
param(
	[string]$GameDir = "C:Program Files (x86)SteamsteamappscommonUNDER NIGHT IN-BIRTH II Sys Celes"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

if (Get-Process uni2 -ErrorAction SilentlyContinue) {
	throw "Close the game first (uni2.exe is running)."
}

$built = Join-Path $root "binGreatLobby.dll"
if (-not (Test-Path $built)) { throw "Build first (scriptsuild.ps1): $built does not exist." }

$addon = Join-Path $GameDir "UNI2-IMAddonsGreatLobby"
New-Item -ItemType Directory -Force $addon | Out-Null
Copy-Item $built $addon -Force
Copy-Item (Join-Path $root "addonaddon.ini") $addon -Force

$assets = Join-Path $addon "great-lobby"
New-Item -ItemType Directory -Force $assets | Out-Null
Copy-Item (Join-Path $root "resourcegreat-lobby*") $assets -Recurse -Force

Write-Output "Addon installed in $addon"
