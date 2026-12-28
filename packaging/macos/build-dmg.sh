#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds dist/oriel-<version>-macos-<arch>.dmg (unsigned unless MACOS_SIGN_IDENTITY is set).
# Usage: packaging/macos/build-dmg.sh [version]
# Needs: Xcode command line tools, cmake, ninja, Qt 6 for macOS (QT_ROOT=/path/to/Qt/6.x/macos) and QtKeychain
# (QTKEYCHAIN_ROOT=/path/to/prefix when it is not under QT_ROOT) and dmgbuild (pip install dmgbuild==1.6.7).
# Releases use Qt's OFFICIAL macOS binaries (scripts/ci/install-qt-macos.sh, aqtinstall into ~/Qt-ci): their minos is 14.4, so the
# declared minimum (CMakePresets.json, Info.plist.in) is a true 14.4. Homebrew Qt (QT_ROOT=/opt/homebrew) still works for a local
# build, but its bottles carry the minos of the macOS they were poured on; run it with STRICT_MINOS=0 and the declared minimum is raised.
# CI (release.yml macos job) sets MACOS_SIGN_IDENTITY from secrets, then signs, notarizes and staples the dmg itself.
# Signing with a Developer ID: MACOS_SIGN_IDENTITY="Developer ID Application: Name (TEAMID)" (see docs/build-macos.md).
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$root"
version="${1:-$(sed -n 's/^project(oriel VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)}"; version="${version#v}"
arch="$(uname -m)"; jobs="${JOBS:-4}"
[[ -z "${QT_ROOT:-}" && -d /opt/homebrew/opt/qt ]] && QT_ROOT=/opt/homebrew   # Homebrew default
[[ -n "${QT_ROOT:-}" ]] && export CMAKE_PREFIX_PATH="$QT_ROOT${QTKEYCHAIN_ROOT:+:$QTKEYCHAIN_ROOT}" PATH="$QT_ROOT/bin:$PATH"

# .icns from the 1024 px PNG
iconset="$root/build/oriel.iconset"; rm -rf "$iconset"; mkdir -p "$iconset"
src="$root/packaging/icons/oriel-1024.png"
for s in 16 32 128 256 512; do
  sips -z $s $s "$src" --out "$iconset/icon_${s}x${s}.png" >/dev/null
  sips -z $((s*2)) $((s*2)) "$src" --out "$iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$iconset" -o "$root/packaging/macos/oriel.icns"

# Same deployment target for everything this script compiles as the macos-release preset and Info.plist.in declare
# (the preset is the single source; the vtool check below fails the build if they and the bundle disagree).
export MACOSX_DEPLOYMENT_TARGET="$(sed -n 's/.*"CMAKE_OSX_DEPLOYMENT_TARGET": *"\([0-9.]*\)".*/\1/p' "$root/CMakePresets.json" | head -1)"
# A version argument means a release build: -DORIEL_RELEASE=ON keeps the "+<hash>" dev build id out of the version
# (a shallow checkout by SHA has no tag, so the tag lookup in cmake/OrielVersion.cmake cannot tell).
rel=(); [[ -n "${1:-}" ]] && rel=(-DORIEL_RELEASE=ON)
cmake --preset macos-release -DABP_VERSION="$version" "${rel[@]}"
cmake --build build/macos-release -j"$jobs"
app="$root/build/macos-release/oriel.app"

macdeployqt "$app" -qmldir="$root/qml" ${MACOS_SIGN_IDENTITY:+-codesign="$MACOS_SIGN_IDENTITY"}
# Homebrew's split Qt leaves plugins whose frameworks are not in the bundle (QtPdf comes from qtwebengine,
# the virtual keyboard is not used). macdeployqt reports "Cannot resolve rpath" and the plugin would then load
# a second copy of QtCore from /opt/homebrew at run time. Drop every plugin or qml module that needs a
# framework we did not bundle.
contents="$app/Contents"
find "$contents/PlugIns" "$contents/Resources/qml" -name '*.dylib' 2>/dev/null | while read -r f; do
  [[ -e "$f" ]] || continue   # dangling symlink into a plugin dir we already pruned; deleted below
  for dep in $(otool -L "$f" | awk 'NR>1 && $1 ~ /^@rpath\// {print $1}'); do
    name="${dep#@rpath/}"
    if [[ ! -e "$contents/Frameworks/$name" && ! -e "$contents/Frameworks/$(basename "$name")" ]]; then
      echo "removing $f (needs unbundled $name)"; rm -f "$f"; break
    fi
  done
done
# The app uses no QtSql. Qt's sql driver plugins (odbc, psql, mimer, ...) link database client libraries that are not in the bundle
# (Homebrew's unixodbc on the build machine), so they are dropped instead of shipped half-linked.
rm -rf "$contents/PlugIns/sqldrivers"
# Qt's official macOS binaries ship an FFmpeg media backend next to the AVFoundation one. The app pins the darwin backend
# (src/app/main.cpp), so the FFmpeg plugin and libraries are dead weight (and an LGPL notice duty): drop them.
rm -f "$contents"/PlugIns/multimedia/libffmpegmediaplugin.dylib
find "$contents/Frameworks" -maxdepth 1 \( -name 'libav*' -o -name 'libsw*' \) -exec rm -f {} + 2>/dev/null
# Read aloud ("Listen" in the reader) is optional: when the build linked QtTextToSpeech, macdeployqt must have copied the
# framework and the texttospeech plugin (AVFoundation speech). A missing plugin only hides the feature at run time, so warn.
if otool -L "$contents/MacOS/oriel" | grep -q QtTextToSpeech; then
  [[ -e "$contents/Frameworks/QtTextToSpeech.framework" ]] || { echo "ERROR: QtTextToSpeech linked but not bundled" >&2; exit 1; }
  ls "$contents"/PlugIns/texttospeech/*.dylib >/dev/null 2>&1 || echo "WARNING: no PlugIns/texttospeech/*.dylib in the bundle; the Listen button will not appear" >&2
fi
# Licence texts come from CMake (Resources/licenses); refuse a GPL/nonfree FFmpeg (Homebrew's is --enable-gpl).
for f in LICENSE THIRD-PARTY-NOTICES.md LICENSES; do
  [[ -e "$contents/Resources/licenses/$f" ]] || { echo "ERROR: $f missing from Resources/licenses" >&2; exit 1; }
done
# macOS plays audio through AVFoundation (Qt's darwin media plugin), so no FFmpeg is bundled: its absence is fine,
# a bundled GPL/nonfree FFmpeg is not. (Set REQUIRE_FFMPEG=1 to demand one, e.g. for a Qt build using the ffmpeg backend.)
REQUIRE_FFMPEG="${REQUIRE_FFMPEG:-0}" "$root/packaging/check-ffmpeg-license.sh" "$app"
# macdeployqt may write the build machine's qml dir into Resources/qt.conf (QmlImports); the app must not
# reference it. The QML module is compiled into the executable (qrc:/qt/qml/OrielUi), Qt's own qml dir is
# found relative to the bundle.
if [[ -f "$contents/Resources/qt.conf" ]]; then
  sed -i '' '/^QmlImports/d' "$contents/Resources/qt.conf"
  if grep -E '^[A-Za-z]+ *= */' "$contents/Resources/qt.conf"; then echo "ERROR: qt.conf has absolute paths" >&2; exit 1; fi
fi
# Dangling symlinks (macdeployqt copies qml module symlinks whose targets were removed above) break
# 'codesign --verify --deep --strict'.
find "$app" -type l | while read -r l; do
  [[ -e "$l" ]] || { echo "removing dangling symlink $l"; rm -f "$l"; }
done
if otool -L "$contents/MacOS/oriel" | grep -q /opt/homebrew; then echo "ERROR: executable links Homebrew" >&2; exit 1; fi

# The declared minimum macOS must be what the bundle can run on. vtool reports each Mach-O file's minos; the highest one is the
# real minimum. By default (STRICT_MINOS=1) a file above LSMinimumSystemVersion fails the build. Homebrew bottles are built for the
# macOS they were poured on (Qt, ICU, OpenSSL carry minos 26/27), so a Homebrew bundle needs STRICT_MINOS=0, which raises the
# declared minimum to what the bundle needs instead.
plist="$contents/Info.plist"
declared="$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$plist")"
max_minos="0"; max_file=""
while IFS= read -r -d '' f; do
  file -b "$f" | grep -q 'Mach-O' || continue
  m="$(vtool -show-build "$f" 2>/dev/null | awk '$1=="minos"{print $2; exit}')"
  [[ -n "$m" ]] || continue
  if [[ "$(printf '%s\n%s\n' "$max_minos" "$m" | sort -V | tail -1)" != "$max_minos" ]]; then max_minos="$m"; max_file="${f#"$app"/}"; fi
done < <(find "$app" -type f -print0)
echo "minos: highest bundled minimum macOS is $max_minos ($max_file); Info.plist declares $declared"
if [[ "$(printf '%s\n%s\n' "$declared" "$max_minos" | sort -V | tail -1)" != "$declared" ]]; then
  if [[ "${STRICT_MINOS:-1}" == 1 ]]; then echo "ERROR: a bundled file needs macOS $max_minos but LSMinimumSystemVersion is $declared" >&2; exit 1; fi
  echo "WARNING: raising LSMinimumSystemVersion $declared -> $max_minos (the bundled libraries need it); build against official Qt (scripts/ci/install-qt-macos.sh) to lower it" >&2
  /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion $max_minos" "$plist"
fi

# Signing is the LAST thing that touches the bundle: any file removed or edited afterwards breaks the seal.
if [[ -z "${MACOS_SIGN_IDENTITY:-}" ]]; then
  codesign --force --deep --sign - "$app"      # ad-hoc: required for arm64 to launch at all
  codesign --verify --deep --strict --verbose=2 "$app"
else
  # macdeployqt signs every nested binary but without hardened runtime or our entitlements;
  # re-sign the whole bundle with both (needed for notarization).
  codesign --force --deep --timestamp --options runtime \
    --entitlements "$root/packaging/macos/entitlements.plist" --sign "$MACOS_SIGN_IDENTITY" "$app"
  codesign --verify --deep --strict --verbose=2 "$app"
fi

mkdir -p dist; dmg="dist/oriel-$version-macos-$arch.dmg"
# dmgbuild (pip, pinned in the workflows) lays out the installer window without Finder; the dmg itself is signed afterwards
# (release.yml, with notarization) or left ad hoc. The app inside carries its own signature from above.
"$root/packaging/macos/dmg/make-dmg.sh" "$app" "$dmg" "Oriel $version"
ls -la dist
# The packed dmg is mounted and started offscreen (no window server needed); always on.
"$root/packaging/macos/check-dmg.sh" "$dmg" "$version"
# The real-window smoke test needs a window server (a logged-in session); SKIP_SMOKE=1 skips it.
if [[ "${SKIP_SMOKE:-0}" != 1 ]]; then
  "$root/packaging/macos/smoke-test.sh" "$app"
fi
