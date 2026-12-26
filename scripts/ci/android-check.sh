#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Android CI check: the pure-Java unit tests and an arm64 debug APK build (nothing is uploaded).
#   scripts/ci/android-check.sh [build-dir]       (default build/android)
# Toolchain defaults match docs/build-android.md on the lab machine "orion"; override with the usual variables
# (QT_ROOT, ANDROID_SDK_ROOT, ANDROID_NDK_ROOT, ORIEL_JAVA_HOME, ABP_ANDROID_OPENSSL_DIR).
# Prints the APK path as its last line.
set -euo pipefail
cd "$(dirname "$0")/../.."
build="${1:-build/android}"
Q="${QT_ROOT:-$HOME/Qt/6.12.1}"
export ANDROID_SDK_ROOT="${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}"
export ANDROID_HOME="$ANDROID_SDK_ROOT"
if [ -z "${ANDROID_NDK_ROOT:-}" ]; then
  ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/30.0.16248370"
  # Another image (the AWS pool) may carry a different NDK: take the newest one installed.
  [ -d "$ANDROID_NDK_ROOT" ] || ANDROID_NDK_ROOT="$(ls -d "$ANDROID_SDK_ROOT"/ndk/*/ 2>/dev/null | sort -V | tail -1 | sed 's:/$::')"
fi
export ANDROID_NDK_ROOT
# A JDK with javac is needed, so the runner's default JAVA_HOME (an Android Studio JBR) is replaced.
JAVA_HOME="${ORIEL_JAVA_HOME:-$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2}"
if [ ! -x "$JAVA_HOME/bin/javac" ]; then   # other images: any installed JDK with javac
  for j in /usr/lib/jvm/java-21-* /usr/lib/jvm/*; do
    if [ -x "$j/bin/javac" ]; then JAVA_HOME="$j"; break; fi
  done
fi
export JAVA_HOME
export PATH="$JAVA_HOME/bin:$PATH"
lowprio=(env)
if [ "${CI_NICE:-1}" != 0 ]; then
  lowprio=(nice -n 19)
  command -v ionice >/dev/null && lowprio+=(ionice -c3)
fi

echo "== java unit tests"
ANDROID_JAR="$(ls -d "$ANDROID_SDK_ROOT"/platforms/android-*/android.jar | sort -V | tail -1)"
export ANDROID_JAR
sh packaging/android/test/run.sh

echo "== arm64 debug apk"
export CCACHE_BASEDIR="$PWD" CCACHE_NOHASHDIR=1   # cache hits across the per-run workspace directories
launcher=()
if command -v ccache >/dev/null; then
  launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi
"$Q/android_arm64_v8a/bin/qt-cmake" -S . -B "$build" -G Ninja \
  -DQT_HOST_PATH="$Q/gcc_64" -DANDROID_SDK_ROOT="$ANDROID_SDK_ROOT" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DCMAKE_BUILD_TYPE=Debug -DABP_BUILD_TESTS=OFF \
  -DABP_ANDROID_OPENSSL_DIR="${ABP_ANDROID_OPENSSL_DIR:-$HOME/Android/openssl3}" "${launcher[@]}"
"${lowprio[@]}" ninja -C "$build" -j"${CI_JOBS:-4}" apk
apk="$(find "$build/android-build/build/outputs/apk/debug" -name '*.apk' | head -1)"
test -n "$apk" || { echo "no debug apk produced" >&2; exit 1; }
ls -l "$apk"
packaging/android/check-apk.sh "$apk" "$(sed -n 's/^project(oriel VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"   # R3B-7
echo "$apk"
