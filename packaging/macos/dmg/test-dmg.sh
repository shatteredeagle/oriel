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
# The layout itself: read the mounted .DS_Store and compare with settings.py (ds_store is a dmgbuild dependency).
python3 -I - "$mnt/.DS_Store" "$here/settings.py" <<'PY' || fail=1
import sys
from ds_store import DSStore
ds_path, settings_path = sys.argv[1:3]
ns = {"defines": {"app": "x", "license": "x", "notices": "x", "background": "x"}}
exec(open(settings_path).read(), ns)
errs = []
with DSStore.open(ds_path, "r") as d:
    (x, y), (w, h) = ns["window_rect"]
    want = f"{{{{{x}, {y}}}, {{{w}, {h}}}}}"
    got = d["."]["bwsp"].get("WindowBounds")
    if got != want: errs.append(f"WindowBounds {got!r} != {want!r}")
    for name in ("Oriel.app", "Applications"):
        got = d[name]["Iloc"]; want = ns["icon_locations"][name]
        if tuple(got) != tuple(want): errs.append(f"Iloc[{name}] {got!r} != {want!r}")
    icvp = d["."]["icvp"]
    if icvp.get("backgroundType") != 2: errs.append(f"backgroundType {icvp.get('backgroundType')!r} != 2 (image)")
    if b".background" not in bytes(icvp.get("backgroundImageAlias", b"")): errs.append("background alias does not reference .background")
    if icvp.get("iconSize") != ns["icon_size"]: errs.append(f"iconSize {icvp.get('iconSize')!r} != {ns['icon_size']}")
if errs:
    print("FAIL: .DS_Store does not match settings.py:"); [print("  " + e) for e in errs]; sys.exit(1)
print(".DS_Store layout matches settings.py")
PY
(( fail )) && exit 1
echo "dmg layout OK"
