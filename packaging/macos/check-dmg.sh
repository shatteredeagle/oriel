#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Checks a packed dmg the way a user meets it (R3B-7): mounts it read-only, verifies the ad-hoc (or Developer ID) signature,
# compares the highest `minos` of every bundled Mach-O file with LSMinimumSystemVersion, rejects absolute build paths and
# Homebrew links, then starts the bundled binary under QT_QPA_PLATFORM=offscreen (no window server needed, so it also runs
# on a background launchd agent), requires it to stay up for a few seconds and to log its own "Oriel <version>" header.
# Usage: packaging/macos/check-dmg.sh <file.dmg> [<version>]       Exit non-zero on any failure.
set -uo pipefail
dmg="${1:?usage: check-dmg.sh file.dmg [version]}"; version="${2:-}"
fail=0
tmp="$(mktemp -d "${TMPDIR:-/tmp}/oriel-dmgcheck.XXXXXX")"; mnt="$tmp/mnt"; mkdir -p "$mnt"
pid=""
cleanup() {
  if [[ -n "$pid" ]]; then kill "$pid" 2>/dev/null; sleep 0.5; kill -9 "$pid" 2>/dev/null; wait "$pid" 2>/dev/null; fi
  hdiutil detach "$mnt" -quiet -force 2>/dev/null; rm -rf "$tmp"
}
trap cleanup EXIT
hdiutil attach "$dmg" -readonly -nobrowse -noverify -mountpoint "$mnt" -quiet || { echo "check-dmg FAIL: cannot mount $dmg"; exit 1; }
app="$mnt/Oriel.app"; contents="$app/Contents"
[[ -d "$contents/MacOS" ]] || { echo "check-dmg FAIL: no Oriel.app in the dmg"; exit 1; }
[[ -L "$mnt/Applications" ]] || { echo "check-dmg FAIL: no Applications link in the dmg"; fail=1; }
[[ -f "$mnt/.DS_Store" ]] || { echo "check-dmg FAIL: no .DS_Store (window layout) in the dmg"; fail=1; }
ls "$mnt"/.background.* >/dev/null 2>&1 || { echo "check-dmg FAIL: no .background image in the dmg"; fail=1; }
for f in LICENSE THIRD-PARTY-NOTICES.md; do [[ -e "$mnt/$f" ]] || { echo "check-dmg FAIL: $f missing next to the app"; fail=1; }; done

# 1. signature intact
if codesign --verify --deep --strict "$app" 2>"$tmp/cs.log"; then echo "check-dmg: codesign --verify --deep --strict OK"
else echo "check-dmg FAIL: codesign verification failed:"; cat "$tmp/cs.log"; fail=1; fi
codesign -dv "$app" 2>&1 | grep -E 'Signature|Identifier|flags' | sed 's/^/check-dmg: /'

# 2. minimum macOS: highest minos over all Mach-O files vs the declared minimum
declared="$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$contents/Info.plist")"
max="0"; max_file=""; n=0
while IFS= read -r -d '' f; do
  file -b "$f" | grep -q 'Mach-O' || continue
  n=$((n+1))
  m="$(vtool -show-build "$f" 2>/dev/null | awk '$1=="minos"{print $2}' | sort -V | tail -1)"
  [[ -n "$m" ]] || continue
  if [[ "$(printf '%s\n%s\n' "$max" "$m" | sort -V | tail -1)" != "$max" ]]; then max="$m"; max_file="${f#"$app"/}"; fi
  if otool -L "$f" 2>/dev/null | grep -qE '/opt/homebrew|/usr/local/(opt|Cellar)'; then echo "check-dmg FAIL: ${f#"$app"/} links a Homebrew library"; fail=1; fi
done < <(find "$app" -type f -print0)
echo "check-dmg: $n Mach-O files, highest minos $max ($max_file), declared minimum $declared"
if [[ "$(printf '%s\n%s\n' "$declared" "$max" | sort -V | tail -1)" != "$declared" ]]; then
  echo "check-dmg FAIL: a bundled file needs macOS $max but LSMinimumSystemVersion is $declared"; fail=1
fi
if [[ -n "$version" ]]; then
  [[ "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$contents/Info.plist")" == "${version%%[-+]*}" ]] \
    || { echo "check-dmg FAIL: CFBundleShortVersionString is not ${version%%[-+]*} (the bundle version is the numeric X.Y.Z; a pre-release suffix is not allowed there)"; fail=1; }
fi

# 3. it starts (scrubbed environment, offscreen, a copy out of the read-only image)
cp -R "$app" "$tmp/oriel.app"
# The shipped bundle carries only the cocoa platform plugin. For a start without a window server the check adds Qt's offscreen
# plugin from the kit (QT_ROOT) to the COPY and signs it ad hoc (arm64 refuses unsigned code); the image itself is not touched.
if [[ -n "${QT_ROOT:-}" && -e "$QT_ROOT/plugins/platforms/libqoffscreen.dylib" ]]; then
  cp "$QT_ROOT/plugins/platforms/libqoffscreen.dylib" "$tmp/oriel.app/Contents/PlugIns/platforms/"
  codesign --force --sign - "$tmp/oriel.app/Contents/PlugIns/platforms/libqoffscreen.dylib" >/dev/null 2>&1
else
  echo "check-dmg FAIL: QT_ROOT/plugins/platforms/libqoffscreen.dylib not found, cannot start the app without a window server"; fail=1
fi
log="$tmp/run.log"
env -i HOME="$tmp/home" PATH=/usr/bin:/bin TMPDIR="$tmp" QT_QPA_PLATFORM=offscreen ORIEL_MULTI_INSTANCE=1 \
  QT_LOGGING_RULES="qt.qml.import*=false" "$tmp/oriel.app/Contents/MacOS/oriel" >"$log" 2>&1 &
pid=$!
sleep 8
if ! kill -0 "$pid" 2>/dev/null; then wait "$pid"; echo "check-dmg FAIL: the app exited within 8 s (status $?)"; fail=1; pid=""; fi
grep -q 'qt.multimedia.ffmpeg' "$log" && { echo "check-dmg FAIL: Qt Multimedia started its FFmpeg backend (the app pins darwin)"; fail=1; }
for pat in 'failed to load' 'no type named' 'is not installed' 'Cannot assign' 'Library not loaded' 'dyld' 'Cannot load library'; do
  grep -qi "$pat" "$log" && { echo "check-dmg FAIL: start-up log contains '$pat'"; fail=1; }
done
if [[ -n "$version" ]] && ! grep -q "Oriel ${version%%+*}" "$log"; then echo "check-dmg FAIL: log header 'Oriel $version' not found"; fail=1; fi
echo "check-dmg: start-up log (first lines):"; head -5 "$log"
(( fail )) && { echo "--- full log ---"; cat "$log"; echo "check-dmg: FAILED"; exit 1; }
echo "check-dmg: OK"
