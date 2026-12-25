# SPDX-License-Identifier: MIT
# Windows counterpart of check-ffmpeg-license.sh: exits 1 if a staged folder bundles an FFmpeg built
# with --enable-gpl / --enable-nonfree (or GPL-only codec DLLs). See docs/licensing.md.
#   pwsh packaging\check-ffmpeg-license.ps1 <staging-dir>
# Runs in the Package step of windows.yml in CI; not tried on a Windows desktop by hand.
param([Parameter(Mandatory = $true)][string]$Dir, [switch]$RequireFfmpeg)
$bad = $false; $found = 0
$libs = Get-ChildItem -Recurse -File $Dir | Where-Object { $_.Name -match '^(avcodec|avformat|avutil|swresample|swscale|postproc|avfilter|avdevice)-\d+\.dll$' }
foreach ($f in $libs) {
  $found++
  $text = [System.Text.Encoding]::GetEncoding(28591).GetString([System.IO.File]::ReadAllBytes($f.FullName))
  if ($text -match '--enable-(gpl|nonfree)' -or $text -match 'license: (GPL|nonfree)') {
    Write-Host "FAIL  $($f.FullName): GPL or nonfree FFmpeg build" -ForegroundColor Red; $bad = $true
  } else { Write-Host "ok    $($f.FullName)" }
}
$gplOnly = Get-ChildItem -Recurse -File $Dir | Where-Object { $_.Name -match '^(lib)?(x264|x265|xvidcore|fdk-aac|vidstab|rubberband|postproc)' }
foreach ($f in $gplOnly) { Write-Host "FAIL  $($f.FullName) is a GPL-only or non-redistributable codec library" -ForegroundColor Red; $bad = $true }
if ($found -eq 0) {
  if ($RequireFfmpeg) { Write-Host "FAIL  no bundled FFmpeg found" -ForegroundColor Red; exit 1 }
  Write-Host "NOTE  no bundled FFmpeg DLLs found in $Dir; this script cannot vouch for the FFmpeg used at run time."
}
if ($bad) { Write-Host "FFmpeg licence check FAILED. Use Qt's official binaries (LGPL FFmpeg). See docs/licensing.md." -ForegroundColor Red; exit 1 }
Write-Host "FFmpeg licence check passed ($found file(s) inspected)."
exit 0
