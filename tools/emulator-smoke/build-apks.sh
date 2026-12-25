#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds the two x86_64 debug APKs the smoke test needs: A (0.2.0, versionCode 200) and B (same sources, 0.2.1, versionCode 201).
# Output: $ORIEL_EMU_APKS/oriel-A.apk and oriel-B.apk. Build dir and output default to ~/.cache (never /tmp).
set -euo pipefail
SRC=$(cd "$(dirname "$0")/../.." && pwd)
BUILD=${ORIEL_EMU_BUILD:-$HOME/.cache/oriel-wt-emu}
OUT=${ORIEL_EMU_APKS:-$HOME/.cache/oriel-emu/apks}
export ANDROID_SDK_ROOT=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk} ANDROID_HOME=${ANDROID_HOME:-$HOME/Android/Sdk}
export ANDROID_NDK_ROOT=${ANDROID_NDK_ROOT:-$ANDROID_SDK_ROOT/ndk/30.0.16248370}
export JAVA_HOME=${JAVA_HOME:-$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2}
export PATH=$JAVA_HOME/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH
Q=${QT_ROOT:-$HOME/Qt/6.12.1}
mkdir -p "$OUT"
for v in A:0.2.0 B:0.2.1; do
  tag=${v%%:*}; ver=${v##*:}
  "$Q/android_x86_64/bin/qt-cmake" -S "$SRC" -B "$BUILD" -G Ninja \
    -DQT_HOST_PATH="$Q/gcc_64" -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
    -DCMAKE_BUILD_TYPE=Debug -DABP_BUILD_TESTS=OFF -DABP_DEV_TOKEN=ON -DABP_VERSION=$ver \
    -DABP_ANDROID_OPENSSL_DIR="$HOME/Android/openssl3"
  nice -n 19 ninja -C "$BUILD" -j"${JOBS:-8}" apk
  cp "$BUILD/android-build/build/outputs/apk/debug/android-build-debug.apk" "$OUT/oriel-$tag.apk"
  echo "built $OUT/oriel-$tag.apk"
done
