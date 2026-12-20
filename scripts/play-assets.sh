#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Regenerates the Play Store graphics in docs/play/assets from the brand colours and the headphones of
# packaging/icons/oriel.svg (needs rsvg-convert). The Android launcher icon itself is hand-written vector XML in
# packaging/android/res (drawable/ic_launcher_*.xml); change both together.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=$here/docs/play/assets
mkdir -p "$out"
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
bg='#2f4858'; fg='#f2efe9'
phones='<path d="M64 150v-22a64 64 0 0 1 128 0v22" fill="none" stroke="'$fg'" stroke-width="14" stroke-linecap="round"/>
<rect x="56" y="144" width="30" height="58" rx="12" fill="'$fg'"/><rect x="170" y="144" width="30" height="58" rx="12" fill="'$fg'"/>'

# 512 x 512 store icon: full bleed square, Play applies the corner mask.
cat > "$tmp/icon.svg" <<EOF
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 256 256" width="512" height="512"><rect width="256" height="256" fill="$bg"/>$phones</svg>
EOF
rsvg-convert "$tmp/icon.svg" -o "$out/icon-512.png"

# 1024 x 500 feature graphic.
cat > "$tmp/feature.svg" <<EOF
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1024 500" width="1024" height="500"><rect width="1024" height="500" fill="$bg"/>
<g transform="translate(70 50) scale(1.6)">$phones</g>
<text x="440" y="260" font-family="DejaVu Sans, Noto Sans, sans-serif" font-size="120" font-weight="bold" fill="$fg">Oriel</text>
<text x="444" y="330" font-family="DejaVu Sans, Noto Sans, sans-serif" font-size="34" fill="$fg">Your audiobooks, anywhere</text>
</svg>
EOF
rsvg-convert "$tmp/feature.svg" -o "$out/feature-graphic.png"
echo "$out"; ls -l "$out"
