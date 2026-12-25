#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Desktop build, ctest and the QML suites. One script for the Linux and macOS Forgejo jobs and for a dev machine.
#   scripts/ci/build-test.sh [build-dir]        (default build/ci)
# Environment (all optional):
#   CI_BUILD_TYPE   Debug (default) or Release
#   CI_PREFIX_PATH  CMAKE_PREFIX_PATH; default /opt/homebrew on macOS, empty (system Qt) on Linux
#   QMLTESTRUNNER   default /usr/lib/qt6/bin/qmltestrunner on Linux, $(brew --prefix qtdeclarative)/bin on macOS
#   CI_JOBS         build parallelism (default 4); ctest runs with -j2
#   CI_NICE         set to 0 to skip `nice -n 19`
# Tests run offscreen with the software scene graph. The QML suites use a scratch XDG_CONFIG_HOME
# (mockups/tests/run.sh), and the ctest run gets its own so no test touches the real user config.
set -euo pipefail
cd "$(dirname "$0")/../.."
build="${1:-build/ci}"
os="$(uname -s)"
jobs="${CI_JOBS:-4}"
lowprio=(env)   # `env cmd` is a no-op prefix; an empty array would break `set -u` on the stock macOS bash 3.2
if [ "$os" = Darwin ]; then
  # The macmini runner is a launchd agent with ProcessType=Background: macOS pins everything it starts to the efficiency
  # cores and throttles its I/O, which made timing-sensitive tests slow and flaky (api_audio_sync, reader_ui_page).
  # Drop that policy for this script and its children; the Mac is a dedicated builder, so no extra nice either.
  taskpolicy -B -p $$ 2>/dev/null || true
  : "${CI_NICE:=0}"
fi
if [ "${CI_NICE:-1}" != 0 ]; then
  lowprio=(nice -n 19)
  command -v ionice >/dev/null && lowprio+=(ionice -c3)
fi

prefix="${CI_PREFIX_PATH:-}"
ctest_extra=(--output-on-failure)
if [ "$os" = Darwin ]; then
  export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
  prefix="${prefix:-/opt/homebrew}"
  : "${QMLTESTRUNNER:=$(brew --prefix qtdeclarative)/bin/qmltestrunner}"
  ctest_extra+=(--repeat until-pass:3)   # docs/ci.md, known flakes
else
  : "${QMLTESTRUNNER:=/usr/lib/qt6/bin/qmltestrunner}"
fi
export QMLTESTRUNNER
# tst_android_java_logic compiles the pure-Java tests: it needs a javac, which a runner's PATH may not have.
if ! command -v javac >/dev/null; then
  for j in "${ORIEL_JAVA_HOME:-}" "${JAVA_HOME:-}" "$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2" /opt/homebrew/opt/openjdk@21; do
    if [ -n "$j" ] && [ -x "$j/bin/javac" ]; then export PATH="$j/bin:$PATH"; break; fi
  done
fi
export QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software

export CCACHE_BASEDIR="$PWD" CCACHE_NOHASHDIR=1   # cache hits across the per-run workspace directories
launcher=()
if command -v ccache >/dev/null; then
  launcher=(-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache)
fi

echo "== configure ($os, ${CI_BUILD_TYPE:-Debug}, prefix '${prefix}')"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE="${CI_BUILD_TYPE:-Debug}" -DABP_BUILD_TESTS=ON -DABP_TTS=AUTO \
  ${prefix:+-DCMAKE_PREFIX_PATH="$prefix"} "${launcher[@]}"

echo "== build"
"${lowprio[@]}" cmake --build "$build" -j"$jobs"

echo "== ctest"
scratch="$(mktemp -d)"; trap 'rm -rf "$scratch"' EXIT
XDG_CONFIG_HOME="$scratch/config" XDG_DATA_HOME="$scratch/data" XDG_CACHE_HOME="$scratch/cache" \
  "${lowprio[@]}" ctest --test-dir "$build" -j2 --timeout 300 "${ctest_extra[@]}"

echo "== QML suites and a11y lint"
bash mockups/tests/run.sh
