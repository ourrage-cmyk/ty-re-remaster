# Build tyrender.dll + TYLauncher.exe (32-bit, llvm-mingw i686, static runtime). Output: SRC\tyrender\out\
# Usage: powershell -NoProfile -File C:\CLAUDE\SRC\tyrender\build.ps1 [-Install]   (-Install copies both into the working game folder)
param([switch]$Install)
$ErrorActionPreference = 'Stop'
$bin = 'C:\CLAUDE\TOOLS\llvm-mingw\llvm-mingw-20261006-ucrt-x86_64\bin'
$src = $PSScriptRoot; $out = Join-Path $src 'out'
New-Item -ItemType Directory -Force $out | Out-Null
# build id = short git sha (+ -dirty when the tree has local edits), shown in the launcher title bar and in the A/B screenshot names
$sha = (git -C $src rev-parse --short HEAD 2>$null); if (-not $sha) { $sha = 'nogit' }
if (git -C $src status --porcelain 2>$null) { $sha += '-dirty' }
# build_id.h: the wide id for the launcher title and the narrow id for tyrender.dll (A/B screenshot names, abshot.inl)
Set-Content -Path (Join-Path $out 'build_id.h') -Value @(('#define TY_BUILD_ID L"' + $sha + '"'), ('#define TY_BUILD_ID_A "' + $sha + '"')) -Encoding ascii
& "$bin\i686-w64-mingw32-clang++.exe" -O2 -shared -static -std=c++17 -Wall "-I$out" -o "$out\tyrender.dll" "$src\tyrender.cpp" '-Wl,--kill-at' -lshell32 -lgdi32
if ($LASTEXITCODE) { throw 'tyrender.dll build failed' }
# Embed the matching tyrender.dll and default ini in the launcher (resources 1 and 2): TYLauncher.exe alone is the release.
$rc = Join-Path $out 'payload.rc'
Set-Content -Path $rc -Value @(('1 RCDATA "' + ("$out\tyrender.dll" -replace '\\', '/') + '"'), ('2 RCDATA "' + ("$src\default_tyrender.ini" -replace '\\', '/') + '"')) -Encoding ascii
& "$bin\i686-w64-mingw32-windres.exe" -O coff -o "$out\payload.res.o" $rc
if ($LASTEXITCODE) { throw 'payload resource build failed' }
& "$bin\i686-w64-mingw32-clang.exe" -O2 -static -municode -mwindows -Wall "-I$out" -o "$out\TYLauncher.exe" "$src\TYLauncher.c" "$out\payload.res.o" -lshell32 -lgdi32 -lgdiplus
if ($LASTEXITCODE) { throw 'TYLauncher.exe build failed' }
# TY HD Renderer Uninstall.exe (no payload), then TY HD Renderer Setup.exe: one file that embeds TYLauncher.exe, the uninstaller,
# tyrender.dll and the default ini (resources 1-4, see installer\setup.c). Both are built from installer\ and share installer\common.inc.
# app.manifest (resource type 24): no administrator prompt just because the file is called Setup
$mf = '1 24 "' + ("$src\installer\app.manifest" -replace '\\', '/') + '"'
Set-Content -Path "$out\uninstall.rc" -Value $mf -Encoding ascii
& "$bin\i686-w64-mingw32-windres.exe" -O coff -o "$out\uninstall.res.o" "$out\uninstall.rc"
if ($LASTEXITCODE) { throw 'uninstaller resource build failed' }
& "$bin\i686-w64-mingw32-clang.exe" -O2 -static -municode -mwindows -Wall "-I$out" -o "$out\TY HD Renderer Uninstall.exe" "$src\installer\uninstall.c" "$out\uninstall.res.o" -lole32 -lshell32 -ladvapi32
if ($LASTEXITCODE) { throw 'uninstaller build failed' }
$srp = Join-Path $out 'setup_payload.rc'
Set-Content -Path $srp -Value @($mf, ('1 RCDATA "' + ("$out\TYLauncher.exe" -replace '\\', '/') + '"'), ('2 RCDATA "' + ("$out\TY HD Renderer Uninstall.exe" -replace '\\', '/') + '"'), ('3 RCDATA "' + ("$out\tyrender.dll" -replace '\\', '/') + '"'), ('4 RCDATA "' + ("$src\default_tyrender.ini" -replace '\\', '/') + '"')) -Encoding ascii
& "$bin\i686-w64-mingw32-windres.exe" -O coff -o "$out\setup_payload.res.o" $srp
if ($LASTEXITCODE) { throw 'setup payload resource build failed' }
& "$bin\i686-w64-mingw32-clang.exe" -O2 -static -municode -mwindows -Wall "-I$out" -o "$out\TY HD Renderer Setup.exe" "$src\installer\setup.c" "$out\setup_payload.res.o" -lole32 -lshell32 -ladvapi32
if ($LASTEXITCODE) { throw 'TY HD Renderer Setup.exe build failed' }
Get-ChildItem $out | Select-Object Name, Length
if ($Install) {
    $g = 'C:\CLAUDE\TY the Tasmanian Tiger'
    Copy-Item "$out\tyrender.dll", "$out\TYLauncher.exe" $g -Force
    "installed to $g (remove tyrender.dll + TYLauncher.exe + tyrender\ + tyrender.log/ini to return to stock)"
}
