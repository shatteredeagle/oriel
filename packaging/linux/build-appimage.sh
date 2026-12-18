#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds dist/oriel-<version>-x86_64.AppImage.
# Usage: packaging/linux/build-appimage.sh [version]   (default: from CMakeLists.txt)
# Needs: cmake, ninja, Qt 6 dev packages, qmake6 on PATH (or QMAKE=...), linuxdeploy and
# linuxdeploy-plugin-qt (set LINUXDEPLOY=/path, or they are downloaded to build/tools).
# Build against Qt's official binaries, not the distro's: a distro FFmpeg is often GPL and the
# packaging/check-ffmpeg-license.sh step below fails the build when it finds one.
# Run it directly on a Linux machine.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"; cd "$root"
version="${1:-$(sed -n 's/^project(oriel VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)}"; version="${version#v}"
nice=(nice -n 19 ionice -c3); jobs="${JOBS:-2}"

"${nice[@]}" cmake --preset release -DABP_VERSION="$version" -DCMAKE_INSTALL_PREFIX=/usr
"${nice[@]}" cmake --build build/release -j"$jobs"
rm -rf build/AppDir; DESTDIR="$root/build/AppDir" cmake --install build/release

tools="$root/build/tools"; mkdir -p "$tools"
ld="${LINUXDEPLOY:-$tools/linuxdeploy-x86_64.AppImage}"
if [[ ! -x "$ld" ]]; then
  curl -fsSL -o "$ld" https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
  curl -fsSL -o "$tools/linuxdeploy-plugin-qt-x86_64.AppImage" https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
  chmod +x "$ld" "$tools/linuxdeploy-plugin-qt-x86_64.AppImage"
fi
export PATH="$tools:$PATH"            # lets linuxdeploy find the qt plugin
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
export APPIMAGE_EXTRACT_AND_RUN=1     # no FUSE needed on build hosts
export QML_SOURCES_PATHS="$root/qml"
export LINUXDEPLOY_OUTPUT_VERSION="$version"
export EXTRA_QT_PLUGINS="multimedia"  # FFmpeg/GStreamer backend plugins for audio
# Read-aloud engine plugins (speechd/flite), only when the build found Qt TextToSpeech (ABP_TTS, optional).
if ldd "$root/build/release/oriel" 2>/dev/null | grep -q libQt6TextToSpeech; then EXTRA_QT_PLUGINS="$EXTRA_QT_PLUGINS;texttospeech"; fi

mkdir -p dist; rm -f dist/*.AppImage
# 1. populate AppDir (copies Qt, FFmpeg and their dependencies in), 2. refuse to ship a GPL/nonfree FFmpeg,
# 3. pack. Qt stays as shared libraries inside the AppImage so users can replace them (docs/licensing.md).
( cd dist && "$ld" --appdir "$root/build/AppDir" --plugin qt \
    -d "$root/packaging/linux/oriel.desktop" \
    -i "$root/packaging/icons/oriel.svg" )
REQUIRE_FFMPEG="${REQUIRE_FFMPEG:-1}" "$root/packaging/check-ffmpeg-license.sh" "$root/build/AppDir"
for f in LICENSE THIRD-PARTY-NOTICES.md LICENSES; do
  [[ -e "$root/build/AppDir/usr/share/doc/oriel/$f" ]] || { echo "ERROR: $f missing from AppDir/usr/share/doc/oriel" >&2; exit 1; }
done
( cd dist && "$ld" --appdir "$root/build/AppDir" --output appimage )
mv dist/*.AppImage "dist/oriel-$version-x86_64.AppImage"
ls -la dist
