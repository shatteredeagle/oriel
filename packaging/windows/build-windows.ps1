# SPDX-License-Identifier: MIT
# Builds the per-user installer and the portable zip into dist\.
#   pwsh packaging\windows\build-windows.ps1 -Version 0.2.0   # default: the version in CMakeLists.txt
# Needs (on PATH or via -QtRoot): Qt 6 MSVC kit (e.g. C:\Qt\6.8.0\msvc2022_64), Visual Studio Build Tools
# in the environment (run from "x64 Native Tools" or let the script call vcvars64), cmake, ninja,
# NSIS (makensis) for the installer. Without makensis only the portable zip is produced.
# Built and packaged in CI on windows-latest; never run on a Windows desktop by hand. See docs/build-windows.md.
param(
  [string]$Version = "",
  [string]$QtRoot = $env:QT_ROOT,
  [int]$Jobs = 8
)
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\..\.."
Set-Location $root
# A version argument means a release build: -DORIEL_RELEASE=ON keeps the "+<hash>" dev build id out of the version.
# @(...) around the whole `if` keeps this an array: a one-item result would unroll to a plain string, and splatting a string passes one argument per character.
$releaseFlag = @(if ($Version) { "-DORIEL_RELEASE=ON" })
if (-not $Version) {   # the single source of truth: project(oriel VERSION X.Y.Z) in CMakeLists.txt
  $Version = (Select-String -Path "$root\CMakeLists.txt" -Pattern '^project\(oriel VERSION ([0-9.]+)').Matches[0].Groups[1].Value
}
$Version = $Version.TrimStart("v")

if ($QtRoot) { $env:CMAKE_PREFIX_PATH = if ($env:CMAKE_PREFIX_PATH) { "$QtRoot;$env:CMAKE_PREFIX_PATH" } else { $QtRoot }; $env:PATH = "$QtRoot\bin;$env:PATH" }
if (-not (Get-Command cl.exe -ErrorAction SilentlyContinue)) {
  $vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath
  cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" && set" | ForEach-Object {
    if ($_ -match '^(.*?)=(.*)$') { Set-Item "env:$($Matches[1])" $Matches[2] } }
}

cmake --preset release "-DABP_VERSION=$Version" @releaseFlag
if ($LASTEXITCODE) { throw "cmake configure failed" }
cmake --build build/release -j $Jobs
if ($LASTEXITCODE) { throw "build failed" }

$stage = "$root\build\win-stage\oriel"
Remove-Item -Recurse -Force "$root\build\win-stage" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$root\build\release\oriel.exe" $stage
# QtKeychain is not a Qt module: windeployqt only finds its DLL when it sits next to the exe. Look for it in the
# CMAKE_PREFIX_PATH entries (bin\ or lib\) or the QTKEYCHAIN_ROOT variable.
foreach ($p in (@($env:QTKEYCHAIN_ROOT) + ($env:CMAKE_PREFIX_PATH -split ';')) | Where-Object { $_ }) {
  $dll = Get-ChildItem -Path $p -Recurse -Filter "qt6keychain.dll" -ErrorAction SilentlyContinue | Select-Object -First 1
  if ($dll) { Copy-Item $dll.FullName $stage; break }
}
windeployqt --release --no-compiler-runtime --qmldir "$root\qml" --no-translations "$stage\oriel.exe"
if ($LASTEXITCODE) { throw "windeployqt failed" }
# The Visual C++ runtime: windeployqt --compiler-runtime copies the redistributable INSTALLER (vc_redist.x64.exe), which
# nothing here runs, so oriel.exe would not start on a Windows without the runtime. Copy the runtime DLLs next to the exe.
Remove-Item "$stage\vc_redist*.exe" -ErrorAction SilentlyContinue
$crtDir = $null
if ($env:VCToolsRedistDir) { $crtDir = Get-ChildItem "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT" -Directory -ErrorAction SilentlyContinue | Select-Object -First 1 }
if (-not $crtDir) { throw "Visual C++ runtime DLLs not found (VCToolsRedistDir is not set: run from a VS developer prompt)" }
Copy-Item "$($crtDir.FullName)\*.dll" $stage
if (-not (Test-Path "$stage\vcruntime140.dll") -or -not (Test-Path "$stage\msvcp140.dll")) { throw "vcruntime140.dll / msvcp140.dll missing from the package" }
# Licence texts: <install dir>\licenses (also in the portable zip), plus the check that no GPL FFmpeg is bundled.
$lic = "$stage\licenses"
New-Item -ItemType Directory -Force "$lic\LICENSES" | Out-Null
Copy-Item "$root\LICENSE", "$root\THIRD-PARTY-NOTICES.md" $lic
Copy-Item "$root\LICENSES\*.txt" "$lic\LICENSES"
Copy-Item "$root\LICENSE" $stage
& "$root\packaging\check-ffmpeg-license.ps1" $stage
if ($LASTEXITCODE) { throw "FFmpeg licence check failed (see docs/licensing.md)" }

# Text for the installer's licence page: MIT plus a pointer to the third-party notices.
$licPage = "$root\build\installer-licence.txt"
(Get-Content "$root\LICENSE" -Raw) + @"


---
Oriel includes third-party software, mainly Qt (LGPL-3.0, used as shared libraries you can replace)
and an LGPL FFmpeg inside Qt Multimedia. Their licences, the Qt source offer and how to replace the Qt
libraries are in THIRD-PARTY-NOTICES.md and the LICENSES folder, installed to the "licenses" folder
next to oriel.exe and shown in Settings > About > Licences.
"@ | Set-Content -Encoding UTF8 $licPage

New-Item -ItemType Directory -Force "$root\dist" | Out-Null

# Portable zip: the marker file turns on portable mode (settings in oriel-data\ beside the exe).
$portable = "$root\build\win-portable\oriel"
Remove-Item -Recurse -Force "$root\build\win-portable" -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $portable | Out-Null
Copy-Item "$stage\*" $portable -Recurse
New-Item -ItemType File "$portable\oriel.portable" | Out-Null
$zip = "$root\dist\oriel-$Version-windows-x64-portable.zip"
Remove-Item $zip -ErrorAction SilentlyContinue
Compress-Archive -Path $portable -DestinationPath $zip
Write-Host "wrote $zip"

# Installer: per-user NSIS (no admin prompt).
$nsis = Get-Command makensis.exe -ErrorAction SilentlyContinue
if (-not $nsis) { $nsis = Get-Item "${env:ProgramFiles(x86)}\NSIS\makensis.exe" -ErrorAction SilentlyContinue }
if ($nsis) {
  # The uninstaller deletes exactly the files installed, never the whole folder (the user may have chosen a folder with other files).
  $list = "$root\build\installer-files.nsh"
  $items = Get-ChildItem $stage -Recurse -Force
  $lines = @()
  foreach ($f in ($items | Where-Object { -not $_.PSIsContainer })) { $lines += 'Delete "$INSTDIR\' + $f.FullName.Substring($stage.Length + 1).Replace('$', '$$') + '"' }
  foreach ($d in ($items | Where-Object { $_.PSIsContainer } | Sort-Object { $_.FullName.Length } -Descending)) { $lines += 'RMDir "$INSTDIR\' + $d.FullName.Substring($stage.Length + 1).Replace('$', '$$') + '"' }
  $lines | Set-Content -Encoding UTF8 $list
  & $nsis.Path /DVERSION=$Version "/DSRCDIR=$stage" "/DUNINSTLIST=$list" "/DLICENSEFILE=$licPage" "/DOUTFILE=$root\dist\oriel-$Version-windows-x64-setup.exe" "$root\packaging\windows\installer.nsi"
  if ($LASTEXITCODE) { throw "makensis failed" }
} else {
  Write-Warning "makensis not found: installer skipped, portable zip only"
}
Get-ChildItem "$root\dist"
