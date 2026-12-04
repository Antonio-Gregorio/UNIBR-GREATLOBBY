# Builds Great Lobby as an IM addon: binGreatLobby.dll (addonGreatLobby.vcxproj).
# Needs IM 1.0.2 or newer in the game (addon API 5).
#
#   powershell -ExecutionPolicy Bypass -File scriptsuild.ps1

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual StudioInstallerswhere.exe'
$msbuild = $null

if (Test-Path $vswhere) {
	$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild**BinMSBuild.exe' | Select-Object -First 1
}

if (-not $msbuild) { throw 'MSBuild not found (install Visual Studio 2022 Build Tools with C++).' }

& $msbuild (Join-Path $root 'addonGreatLobby.vcxproj') -p:Configuration=Release -p:Platform=Win32 -m -nologo -v:m
if ($LASTEXITCODE -ne 0) { throw "addon build failed ($LASTEXITCODE)" }
Write-Output "Built $rootinGreatLobby.dll"
