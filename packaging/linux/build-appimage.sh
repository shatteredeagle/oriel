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

# A version argument means a release build: -DORIEL_RELEASE=ON keeps the "+<hash>" dev build id out of the version
# (a shallow checkout by SHA has no tag, so the tag lookup in cmake/OrielVersion.cmake cannot tell).
rel=(); [[ -n "${1:-}" ]] && rel=(-DORIEL_RELEASE=ON)
"${nice[@]}" cmake --preset release -DABP_VERSION="$version" "${rel[@]}" -DCMAKE_INSTALL_PREFIX=/usr
"${nice[@]}" cmake --build build/release -j"$jobs"
rm -rf build/AppDir; DESTDIR="$root/build/AppDir" cmake --install build/release

tools="$root/build/tools"; mkdir -p "$tools"
# Release tools are pinned by release tag and SHA-256 (never the moving "continuous" release). To update: change the tag
# and the hash together, from the release page, and say so in the commit.
LD_TAG=1-alpha-20251107-1;      LD_SHA=c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d
LDQT_TAG=1-alpha-20250213-1;    LDQT_SHA=15106be885c1c48a021198e7e1e9a48ce9d02a86dd0a1848f00bdbf3c1c92724
RUNTIME_TAG=20251108;           RUNTIME_SHA=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d
fetch() {   # fetch <url> <file> <sha256>
  if ! { [[ -f "$2" ]] && echo "$3  $2" | sha256sum -c - >/dev/null 2>&1; }; then
    curl -fsSL -o "$2" "$1"
    echo "$3  $2" | sha256sum -c - >/dev/null || { echo "ERROR: $(basename "$2") does not match its pinned SHA-256" >&2; rm -f "$2"; exit 1; }
  fi
  chmod +x "$2"
}
if [[ -n "${LINUXDEPLOY:-}" ]]; then ld="$LINUXDEPLOY"   # a hand-supplied linuxdeploy: its plugins must be on PATH
else
  ld="$tools/linuxdeploy-x86_64.AppImage"
  fetch "https://github.com/linuxdeploy/linuxdeploy/releases/download/$LD_TAG/linuxdeploy-x86_64.AppImage" "$ld" "$LD_SHA"
  fetch "https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/$LDQT_TAG/linuxdeploy-plugin-qt-x86_64.AppImage" "$tools/linuxdeploy-plugin-qt-x86_64.AppImage" "$LDQT_SHA"
  fetch "https://github.com/AppImage/type2-runtime/releases/download/$RUNTIME_TAG/runtime-x86_64" "$tools/runtime-x86_64" "$RUNTIME_SHA"
  export LDAI_RUNTIME_FILE="$tools/runtime-x86_64"   # the AppImage runtime (the first code every user runs) comes from the pinned release too
fi
export PATH="$tools:$PATH"            # lets linuxdeploy find the qt plugin
export QMAKE="${QMAKE:-$(command -v qmake6 || command -v qmake)}"
export APPIMAGE_EXTRACT_AND_RUN=1     # no FUSE needed on build hosts
export QML_SOURCES_PATHS="$root/qml"
export LINUXDEPLOY_OUTPUT_VERSION="$version"
export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so"   # headless platform: the start-up check (and users on a server) run with QT_QPA_PLATFORM=offscreen
export EXTRA_QT_PLUGINS="multimedia"  # FFmpeg/GStreamer backend plugins for audio
# Read-aloud engine plugins (speechd/flite), only when the build found Qt TextToSpeech (ABP_TTS, optional).
if ldd "$root/build/release/oriel" 2>/dev/null | grep -q libQt6TextToSpeech; then EXTRA_QT_PLUGINS="$EXTRA_QT_PLUGINS;texttospeech"; fi

# Make linuxdeploy resolve the OFFICIAL Qt: it takes dependencies from what ldd finds for usr/bin/oriel, and a Qt installed
# in /usr on the build host would win over the official kit (the plugin's later copy of the kit's libraries does not
# overwrite a file that is already there). The binary's run path therefore points at the kit and QtKeychain first; the
# check below fails the build if any host Qt still got in. LD_LIBRARY_PATH is not used (it breaks the AppImage helpers).
command -v patchelf >/dev/null || { echo "ERROR: patchelf is required" >&2; exit 1; }
qt_kit="$("$QMAKE" -query QT_INSTALL_PREFIX)"
rpath='$ORIGIN/../lib'
rpath="$qt_kit/lib:$rpath"
IFS=':' read -ra prefixes <<< "${CMAKE_PREFIX_PATH:-}"
for p in "${prefixes[@]}"; do
  for d in "$p/lib" "$p/lib64"; do
    if [[ -d "$d" && "$d" != "$qt_kit/lib" ]] && compgen -G "$d/libqt6keychain*" >/dev/null; then rpath="$d:$rpath"; fi
  done
done
patchelf --set-rpath "$rpath" "$root/build/AppDir/usr/bin/oriel"

mkdir -p dist; rm -f dist/*.AppImage
# 1. populate AppDir (copies Qt, FFmpeg and their dependencies in), 2. refuse to ship a GPL/nonfree FFmpeg,
# 3. pack. Qt stays as shared libraries inside the AppImage so users can replace them (docs/licensing.md).
( cd dist && "$ld" --appdir "$root/build/AppDir" --plugin qt \
    -d "$root/packaging/linux/oriel.desktop" \
    -i "$root/packaging/icons/oriel.svg" )
patchelf --set-rpath '$ORIGIN/../lib' "$root/build/AppDir/usr/bin/oriel"   # no build-machine path in the shipped binary
REQUIRE_FFMPEG="${REQUIRE_FFMPEG:-1}" "$root/packaging/check-ffmpeg-license.sh" "$root/build/AppDir"
# This host is newer than the oldest system we support (glibc 2.34), and linuxdeploy bundles the host's own libraries that
# the official Qt needs (glib, libva, PulseAudio, xcb helpers ...), built for the host's glibc. Take out every bundled
# library that did not come from the Qt kit (or QtKeychain) and needs a newer glibc than the ceiling, and whatever links
# against a removed one: the user's system provides them (they are core desktop libraries), the packed copies would refuse
# to load on anything older than this host. A container with the oldest supported distribution would avoid this step.
ceiling="${MAX_GLIBC:-2.34}"
keepdirs=("$qt_kit/lib"); for d in "${prefixes[@]}"; do [[ -n "$d" && "$d" != / ]] && keepdirs+=("$d/lib" "$d/lib64"); done
removed=()
while :; do
  changed=0
  for f in "$root"/build/AppDir/usr/lib/*.so*; do
    [[ -f "$f" ]] || continue
    name="$(basename "$f")"
    from_kit=0; for d in "${keepdirs[@]}"; do [[ -e "$d/$name" ]] && from_kit=1; done
    [[ $from_kit == 1 ]] && continue
    drop=0
    v="$(objdump -T "$f" 2>/dev/null | grep -o 'GLIBC_[0-9][0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -1 || true)"
    if [[ -n "$v" && "$(printf '%s\n%s\n' "$ceiling" "$v" | sort -V | tail -1)" != "$ceiling" ]]; then drop=1
    else
      for dep in $(readelf -d "$f" 2>/dev/null | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p'); do
        for r in "${removed[@]:-}"; do [[ "$dep" == "$r" ]] && drop=1; done
      done
    fi
    if [[ $drop == 1 ]]; then rm -f "$f"; removed+=("$name"); changed=1; fi
  done
  [[ $changed == 0 ]] && break
done
find "$root/build/AppDir/usr/lib" -xtype l -delete
echo "left to the system (need glibc > $ceiling or depend on such a library): ${removed[*]:-none}"
"$root/packaging/linux/check-appimage.sh" "$root/build/AppDir" "$qt_kit"   # official Qt only, glibc ceiling
for f in LICENSE THIRD-PARTY-NOTICES.md LICENSES; do
  [[ -e "$root/build/AppDir/usr/share/doc/oriel/$f" ]] || { echo "ERROR: $f missing from AppDir/usr/share/doc/oriel" >&2; exit 1; }
done
# the packing call deploys dependencies again; keep the libraries removed above out
excl=(); for r in "${removed[@]:-}"; do [[ -n "$r" ]] && excl+=(--exclude-library "$r"); done
( cd dist && "$ld" --appdir "$root/build/AppDir" "${excl[@]}" --output appimage )
mv dist/*.AppImage "dist/oriel-$version-x86_64.AppImage"
"$root/packaging/linux/check-appimage.sh" "$root/build/AppDir" "$qt_kit" "dist/oriel-$version-x86_64.AppImage" "$version"   # starts offscreen
ls -la dist
