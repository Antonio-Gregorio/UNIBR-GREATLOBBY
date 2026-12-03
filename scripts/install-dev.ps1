# Installs the development build of Great Lobby in the game, as an IM addon:
#   UNI2-IM\Addons\GreatLobby\  <- addon\addon.ini, bin\GreatLobby.dll, resource\great-lobby
# With -WithIm it also puts bin\im\dinput8.dll (IM with addon API v3) in the game folder, keeping the current
# dinput8.dll as dinput8.dll.before-addon-api the first time.
#
# Usage:  powershell -ExecutionPolicy Bypass -File scripts\install-dev.ps1 [-GameDir "<game folder>"] [-WithIm]
param(
	[string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\UNDER NIGHT IN-BIRTH II Sys Celes",
	[switch]$WithIm
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot

if (Get-Process uni2 -ErrorAction SilentlyContinue) {
	throw "Feche o jogo antes (uni2.exe está aberto)."
}

$built = Join-Path $root "bin\GreatLobby.dll"
if (-not (Test-Path $built)) { throw "Compile antes (scripts\build.ps1): $built não existe." }

$addon = Join-Path $GameDir "UNI2-IM\Addons\GreatLobby"
New-Item -ItemType Directory -Force $addon | Out-Null
Copy-Item $built $addon -Force
Copy-Item (Join-Path $root "addon\addon.ini") $addon -Force

$assets = Join-Path $addon "great-lobby"
New-Item -ItemType Directory -Force $assets | Out-Null
Copy-Item (Join-Path $root "resource\great-lobby\*") $assets -Recurse -Force

Write-Output "Addon instalado em $addon"

if ($WithIm) {
	$im = Join-Path $root "bin\im\dinput8.dll"
	if (-not (Test-Path $im)) { throw "Compile o IM antes (scripts\build.ps1 -WithIm): $im não existe." }

	$dll = Join-Path $GameDir "dinput8.dll"
	$backup = Join-Path $GameDir "dinput8.dll.before-addon-api"

	if ((Test-Path $dll) -and -not (Test-Path $backup)) {
		Copy-Item $dll $backup
		Write-Output "Backup do dinput8.dll atual em $backup"
	}

	Copy-Item $im $dll -Force
	Write-Output "IM com a API de addons v3 instalado."
}
