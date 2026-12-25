#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Release build of the Android app: a release APK and an AAB (bundleRelease), arm64-v8a.
#
#   scripts/build-android-release.sh [build-dir]
#
# Signed with the upload key when it is configured (docs/play/signing.md: ~/.oriel/keystore.properties or the
# ORIEL_KEYSTORE_* variables), otherwise the outputs are unsigned. Set ORIEL_DEBUG_SIGN_AAB=1 to sign the AAB with a
# throw-away key made in the build directory (proves the AAB path, not for upload). ORIEL_MINIFY=1 turns R8 on.
# Environment as in docs/build-android.md; defaults below match the dev machine.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
build=${1:-$(mktemp -d "${TMPDIR:-/tmp}/oriel-android-release.XXXXXX")}
Q=${QT_ROOT:-$HOME/Qt/6.12.1}
export ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk} ANDROID_HOME=${ANDROID_HOME:-$HOME/Android/Sdk}
export ANDROID_NDK_ROOT=${ANDROID_NDK_ROOT:-$ANDROID_SDK_ROOT/ndk/30.0.16248370}
export JAVA_HOME=${JAVA_HOME:-$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2}
export PATH=$JAVA_HOME/bin:$PATH

if [ "${ORIEL_DEBUG_SIGN_AAB:-}" = 1 ]; then
    mkdir -p "$build"
    ks=$build/throwaway.jks
    [ -f "$ks" ] || keytool -genkeypair -keystore "$ks" -storepass throwaway -keypass throwaway -alias throwaway \
        -keyalg RSA -keysize 2048 -validity 30 -dname "CN=Oriel throwaway" >/dev/null 2>&1
    export ORIEL_KEYSTORE_FILE=$ks ORIEL_KEYSTORE_PASSWORD=throwaway ORIEL_KEY_ALIAS=throwaway ORIEL_KEY_PASSWORD=throwaway
fi

"$Q/android_arm64_v8a/bin/qt-cmake" -S "$here" -B "$build" -G Ninja \
    -DQT_HOST_PATH="$Q/gcc_64" -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
    -DCMAKE_BUILD_TYPE=Release -DORIEL_RELEASE=ON -DABP_BUILD_TESTS=OFF \
    -DABP_ANDROID_OPENSSL_DIR="${ABP_ANDROID_OPENSSL_DIR:-$HOME/Android/openssl3}"
# apk and aab share one gradle project directory: never run the two targets at the same time.
# When gradle signs the artifact, androiddeployqt (Qt 6.12) fails its final copy step with exit 20 after gradle succeeded,
# because it looks for the "-unsigned" file name. The gradle output is complete, so check for the files instead of the exit code.

rm -rf "$build/android-build/build/outputs/apk/release" "$build/android-build/build/outputs/bundle"   # no stale file can pass the check below
nice -n 19 ninja -C "$build" -j"${JOBS:-3}" apk || echo "ninja apk returned non-zero (see comment above), checking the output"
nice -n 19 ninja -C "$build" -j"${JOBS:-3}" aab || echo "ninja aab returned non-zero (see comment above), checking the output"
out=$build/android-build/build/outputs
apk=$(find "$out/apk/release" -name '*.apk' | head -1)
aab=$out/bundle/release/android-build-release.aab
[ -n "$apk" ] && [ -f "$aab" ] || { echo "build failed: no release apk or aab" >&2; exit 1; }
echo "$apk"; echo "$aab"
