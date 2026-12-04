# Builds dist\GreatLobby-addon.zip: one GreatLobby\ folder (addon.ini, GreatLobby.dll, the screens),
# ready for IM's add-on import (UNI2ModLoader or UNI2-IM\Addons).
#
# Entries use "/" (the zip standard): Windows PowerShell's Compress-Archive writes "\", which Linux tools
# (Ark, unzip) read as part of the file name.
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

