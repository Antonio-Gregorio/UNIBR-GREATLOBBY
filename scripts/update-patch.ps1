# Rewrites patches\im-addon-api.patch from the IM files changed in build\im-api (after editing them there).
# The patch is what Great Lobby needs from IM: the addon API v3 and the spectating / frame pacing changes behind it.
#
# git writes the file itself (--output): piping it through PowerShell would re-encode the text.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$im = Join-Path $root 'build\im-api'
$patch = Join-Path $root 'patches\im-addon-api.patch'

if (-not (Test-Path (Join-Path $im '.git'))) { throw 'build\im-api does not exist yet: run build.ps1 -WithIm first.' }

# New files must be known to git to show up in the diff.
& git -C $im add --intent-to-add -- src
if ($LASTEXITCODE -ne 0) { throw 'git add failed' }

& git -C $im diff HEAD --binary "--output=$patch" -- src UNI2_IM.vcxproj UNI2_IM.vcxproj.filters
if ($LASTEXITCODE -ne 0) { throw 'git diff failed' }

$files = @(Select-String -Path $patch -Pattern '^diff --git ').Count
Write-Output "patch updated: $files IM file(s) -> $patch"
