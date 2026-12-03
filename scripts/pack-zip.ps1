# Builds dist\GreatLobby-addon.zip: one GreatLobby\ folder (addon.ini, GreatLobby.dll, the screens),
# ready for IM's add-on import (UNI2ModLoader or UNI2-IM\Addons).
# With -WithIm, also dist\IM-addon-api.zip with bin\im\dinput8.dll, for testers whose IM has no addon API v3 yet.
#
# Entries use "/" (the zip standard): Windows PowerShell's Compress-Archive writes "\", which Linux tools
# (Ark, unzip) read as part of the file name.
param(
	[switch]$WithIm
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dll = Join-Path $root 'bin\GreatLobby.dll'
$ini = Join-Path $root 'addon\addon.ini'
$resources = Join-Path $root 'resource\great-lobby'
$dist = Join-Path $root 'dist'

if (-not (Test-Path $dll)) { throw "Compile antes (scripts\build.ps1): $dll não existe." }

Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

New-Item -ItemType Directory -Force $dist | Out-Null

function New-Zip([string]$out, [scriptblock]$fill) {
	if (Test-Path $out) { Remove-Item $out -Force }

	$zip = [System.IO.Compression.ZipFile]::Open($out, [System.IO.Compression.ZipArchiveMode]::Create, [System.Text.Encoding]::UTF8)

	try { & $fill $zip }
	finally { $zip.Dispose() }

	$check = [System.IO.Compression.ZipFile]::OpenRead($out)
	$bad = @($check.Entries | Where-Object { $_.FullName.Contains('\') })
	$count = $check.Entries.Count
	$check.Dispose()

	if ($bad.Count -gt 0) { throw "zip has entries with backslashes: $($bad[0].FullName)" }
	Write-Output "zip ok: $count files, all paths with '/' -> $out"
}

function Add-Entry($zip, [string]$source, [string]$entry) {
	[System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $source, $entry.Replace('\', '/'),
		[System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
}

New-Zip (Join-Path $dist 'GreatLobby-addon.zip') {
	param($zip)
	Add-Entry $zip $ini 'GreatLobby/addon.ini'
	Add-Entry $zip $dll 'GreatLobby/GreatLobby.dll'

	Get-ChildItem $resources -Recurse -File | ForEach-Object {
		$relative = $_.FullName.Substring($resources.Length).TrimStart('\')
		Add-Entry $zip $_.FullName ('GreatLobby/great-lobby/' + $relative)
	}
}

if ($WithIm) {
	$im = Join-Path $root 'bin\im\dinput8.dll'
	if (-not (Test-Path $im)) { throw "Compile o IM antes (scripts\build.ps1 -WithIm): $im não existe." }

	New-Zip (Join-Path $dist 'IM-addon-api.zip') {
		param($zip)
		Add-Entry $zip $im 'dinput8.dll'
	}

	# Everything for a player in one folder (and its zip): IM + mod loader + the addon + COMO-INSTALAR.txt,
	# laid out like the game folder. bin\im\UNI2ModLoader.exe comes from an IM build of the same commit.
	$loader = Join-Path $root 'bin\im\UNI2ModLoader.exe'
	$guide = Join-Path $root 'docs\COMO-INSTALAR.txt'
	$bundle = Join-Path $dist 'GreatLobby-pacote'

	if (Test-Path $bundle) { Remove-Item $bundle -Recurse -Force }

	$addonDir = Join-Path $bundle 'UNI2-IM\Addons\GreatLobby'
	New-Item -ItemType Directory -Force (Join-Path $addonDir 'great-lobby') | Out-Null
	Copy-Item $im $bundle
	if (Test-Path $loader) { Copy-Item $loader $bundle } else { Write-Warning "sem ${loader} - o pacote vai sem o mod loader" }
	Copy-Item $guide $bundle
	Copy-Item $ini $addonDir
	Copy-Item $dll $addonDir
	Copy-Item (Join-Path $resources '*') (Join-Path $addonDir 'great-lobby') -Recurse

	New-Zip (Join-Path $dist 'GreatLobby-pacote.zip') {
		param($zip)
		Get-ChildItem $bundle -Recurse -File | ForEach-Object {
			Add-Entry $zip $_.FullName ('GreatLobby-pacote/' + $_.FullName.Substring($bundle.Length).TrimStart('\'))
		}
	}
}
