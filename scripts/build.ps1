# Builds Great Lobby as an IM addon: bin\GreatLobby.dll (addon\GreatLobby.vcxproj).
#
#   powershell -ExecutionPolicy Bypass -File scripts\build.ps1            # the addon
#   powershell -ExecutionPolicy Bypass -File scripts\build.ps1 -WithIm    # the addon and IM with addon API v3
#
# Great Lobby needs IM's addon API version 3 (patches\im-addon-api.patch). Until that is in Zanaylo's IM,
# -WithIm builds it: IM is cloned into build\im-api at the pinned commit, the patch is applied, and the result
# is bin\im\dinput8.dll. To change an IM file: edit it in build\im-api, then run update-patch.ps1.
param(
	[switch]$WithIm
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# The IM version the API patch is made for. Moving to a newer IM: change the commit, build, fix the patch if needed.
$imRepo = 'https://github.com/Zanaylo/UNI2-Improvement-Mod.git'
$imCommit = '27ef20674e2ee458ebda80fb8b210eb1f280dd2f'
$im = Join-Path $root 'build\im-api'
$patch = Join-Path $root 'patches\im-addon-api.patch'

function Invoke-Git {
	& git @args
	if ($LASTEXITCODE -ne 0) { throw "git $($args -join ' ') failed ($LASTEXITCODE)" }
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = $null

if (Test-Path $vswhere) {
	$msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
}

if (-not $msbuild) { throw 'MSBuild not found (install Visual Studio 2022 Build Tools with C++).' }

# 1. The addon
& $msbuild (Join-Path $root 'addon\GreatLobby.vcxproj') -p:Configuration=Release -p:Platform=Win32 -m -nologo -v:m
if ($LASTEXITCODE -ne 0) { throw "addon build failed ($LASTEXITCODE)" }
Write-Output "Built $root\bin\GreatLobby.dll"

if (-not $WithIm) { return }

# 2. IM with the addon API v3, from the pinned commit + the patch
if (-not (Test-Path (Join-Path $im '.git'))) {
	Write-Output "Cloning IM into $im"
	Invoke-Git clone --quiet $imRepo $im
}

& git -C $im cat-file -e "$imCommit^{commit}" 2>$null
if ($LASTEXITCODE -ne 0) { Invoke-Git -C $im fetch --quiet origin }

Invoke-Git -C $im checkout --quiet --force $imCommit
Invoke-Git -C $im reset --quiet --hard $imCommit
Invoke-Git -C $im clean --quiet -fd -e bin -e obj
Invoke-Git -C $im apply --whitespace=nowarn $patch

# IM links RmlUi and FreeType as static libraries (depends\rmlui\lib\Win32\Release), which its repository does not
# ship. They are built once per IM commit with the CMake that comes with Visual Studio, from IM's own sources,
# with the static runtime (/MT) IM uses, and kept in build\deps-<commit>.
function Build-RmlLibs {
	$cache = Join-Path $root ("build\deps-" + $imCommit.Substring(0, 7))
	$libs = Join-Path $cache 'lib'

	if (-not ((Test-Path (Join-Path $libs 'rmlui.lib')) -and (Test-Path (Join-Path $libs 'freetype.lib')))) {
		$cmake = & $vswhere -latest -products * -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' |
			Select-Object -First 1
		if (-not $cmake) { throw 'cmake not found (Visual Studio C++ CMake tools).' }

		$deps = Join-Path $im 'depends'
		$ft = Join-Path $cache 'freetype'
		$rml = Join-Path $cache 'rmlui'
		$common = @('-G', 'Visual Studio 17 2022', '-A', 'Win32', '-DBUILD_SHARED_LIBS=OFF',
			'-DCMAKE_POLICY_DEFAULT_CMP0091=NEW', '-DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded')

		Write-Output 'Building FreeType and RmlUi for IM (once per IM version)'
		& $cmake -S (Join-Path $deps 'freetype') -B $ft @common -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON `
			-DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_BROTLI=ON | Out-Null
		if ($LASTEXITCODE -ne 0) { throw 'FreeType configure failed' }
		& $cmake --build $ft --config Release '--' -m -v:minimal -nologo | Out-Null
		if ($LASTEXITCODE -ne 0) { throw 'FreeType build failed' }

		$ftLib = Join-Path $ft 'Release\freetype.lib'
		& $cmake -S (Join-Path $deps 'rmlui') -B $rml @common -DRMLUI_SAMPLES=OFF -DBUILD_SAMPLES=OFF -DBUILD_TESTING=OFF `
			-DRMLUI_LUA_BINDINGS=OFF "-DFREETYPE_LIBRARY=$ftLib" "-DFREETYPE_INCLUDE_DIRS=$deps\freetype\include" `
			"-DFREETYPE_INCLUDE_DIR_ft2build=$deps\freetype\include" "-DFREETYPE_INCLUDE_DIR_freetype2=$deps\freetype\include" | Out-Null
		if ($LASTEXITCODE -ne 0) { throw 'RmlUi configure failed' }
		& $cmake --build $rml --config Release --target rmlui_core '--' -m -v:minimal -nologo | Out-Null
		if ($LASTEXITCODE -ne 0) { throw 'RmlUi build failed' }

		New-Item -ItemType Directory -Force $libs | Out-Null
		Copy-Item $ftLib $libs -Force
		Copy-Item (Get-ChildItem $rml -Recurse -Filter 'rmlui.lib' | Select-Object -First 1).FullName $libs -Force
	}

	$target = Join-Path $im 'depends\rmlui\lib\Win32\Release'
	New-Item -ItemType Directory -Force $target | Out-Null
	Copy-Item (Join-Path $libs '*.lib') $target -Force
}

Build-RmlLibs

# IM's project asks for the newest toolset; v143 (VS 2022) builds it too.
& $msbuild (Join-Path $im 'UNI2_IM.vcxproj') -p:Configuration=Release -p:Platform=Win32 -p:PlatformToolset=v143 `
	-p:DeployToGame=false -p:EnableLogging=true -m -nologo -v:m
if ($LASTEXITCODE -ne 0) { throw "IM build failed ($LASTEXITCODE)" }

# The mod loader of the same IM version goes in the player bundle.
& $msbuild (Join-Path $im 'UNI2ModLoader.vcxproj') -p:Configuration=Release -p:Platform=Win32 -p:PlatformToolset=v143 `
	-p:DeployToGame=false -m -nologo -v:m
if ($LASTEXITCODE -ne 0) { throw "mod loader build failed ($LASTEXITCODE)" }

$imBin = Join-Path $root 'bin\im'
New-Item -ItemType Directory -Force $imBin | Out-Null
Copy-Item (Join-Path $im 'bin\Release\dinput8.dll') (Join-Path $imBin 'dinput8.dll') -Force
Copy-Item (Join-Path $im 'bin\Release\UNI2ModLoader.exe') (Join-Path $imBin 'UNI2ModLoader.exe') -Force
Write-Output "Built $imBin\dinput8.dll and UNI2ModLoader.exe (IM $($imCommit.Substring(0, 7)) + addon API v3)"
