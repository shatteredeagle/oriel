#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Packs an .app into the Oriel installer dmg (background, icon positions: settings.py) with dmgbuild, which writes the
# window layout itself and needs no Finder. macOS only (tiffutil, hdiutil). Needs `pip install dmgbuild==1.6.7` on PATH.
# Usage: packaging/macos/dmg/make-dmg.sh <app> <out.dmg> <volume name>
set -euo pipefail
app="${1:?usage: make-dmg.sh <app> <out.dmg> <volume name>}"; dmg="${2:?}"; vol="${3:?}"
here="$(cd "$(dirname "$0")" && pwd)"; root="$(cd "$here/../../.." && pwd)"
command -v dmgbuild >/dev/null || { echo "ERROR: dmgbuild not found (pip install dmgbuild==1.6.7)" >&2; exit 1; }
tmp="$(mktemp -d "${TMPDIR:-/tmp}/oriel-dmg.XXXXXX")"; trap 'rm -rf "$tmp"' EXIT
# 1x + @2x become one multi-resolution TIFF so Finder picks the right one on Retina.
tiffutil -cathidpicheck "$here/background.png" "$here/background@2x.png" -out "$tmp/background.tiff"
rm -f "$dmg"
dmgbuild -s "$here/settings.py" \
  -D app="$app" -D license="$root/LICENSE" -D notices="$root/THIRD-PARTY-NOTICES.md" -D background="$tmp/background.tiff" \
  "$vol" "$dmg"
