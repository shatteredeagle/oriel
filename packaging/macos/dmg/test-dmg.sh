#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Cheap CI check of the dmgbuild step: packs a stub Oriel app, mounts the result and checks the layout files.
# No Qt or app build needed. Usage: packaging/macos/dmg/test-dmg.sh   (macOS, dmgbuild on PATH)
set -euo pipefail
here="$(cd "$(dirname "$0")" && pwd)"
tmp="$(mktemp -d "${TMPDIR:-/tmp}/oriel-dmgtest.XXXXXX")"; mnt="$tmp/mnt"; mkdir -p "$mnt"
trap 'hdiutil detach "$mnt" -quiet -force 2>/dev/null; rm -rf "$tmp"' EXIT
mkdir -p "$tmp/oriel.app/Contents/MacOS"; printf '#!/bin/sh\n' > "$tmp/oriel.app/Contents/MacOS/oriel"; chmod +x "$tmp/oriel.app/Contents/MacOS/oriel"
"$here/make-dmg.sh" "$tmp/oriel.app" "$tmp/test.dmg" "Oriel test"
hdiutil attach "$tmp/test.dmg" -readonly -nobrowse -noverify -mountpoint "$mnt" -quiet
fail=0
[[ -d "$mnt/Oriel.app/Contents/MacOS" ]] || { echo "FAIL: no Oriel.app"; fail=1; }
[[ -L "$mnt/Applications" ]] || { echo "FAIL: no Applications link"; fail=1; }
for f in LICENSE THIRD-PARTY-NOTICES.md .DS_Store; do [[ -e "$mnt/$f" ]] || { echo "FAIL: $f missing"; fail=1; }; done
ls "$mnt"/.background.* >/dev/null 2>&1 || { echo "FAIL: no .background image"; fail=1; }
ls -la "$mnt"
(( fail )) && exit 1
echo "dmg layout OK"
