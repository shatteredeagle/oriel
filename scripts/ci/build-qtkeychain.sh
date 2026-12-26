#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds QtKeychain (Qt6 flavour) against the Qt in CMAKE_PREFIX_PATH and installs it to $1.
# Used by CI on Linux, macOS (official Qt) and Windows (git bash), where no package matches the Qt version from install-qt-action.
# Pinned by commit (the tag 0.15.0 points at it): the library stores the sign-in token, so a moved tag must not change it.
# Usage: scripts/ci/build-qtkeychain.sh <install-prefix>
set -euo pipefail
prefix="${1:?install prefix}"
QTKEYCHAIN_COMMIT="ad7344c45a86a4f66cbafc4b081b5f7b876cb0b7"   # 0.15.0
src="$(mktemp -d)"
git init -q "$src/qtkeychain"
git -C "$src/qtkeychain" fetch -q --depth 1 https://github.com/frankosterfeld/qtkeychain.git "$QTKEYCHAIN_COMMIT"
git -C "$src/qtkeychain" checkout -q FETCH_HEAD
[[ "$(git -C "$src/qtkeychain" rev-parse HEAD)" == "$QTKEYCHAIN_COMMIT" ]] || { echo "ERROR: qtkeychain checkout is not the pinned commit" >&2; exit 1; }
extra=()
# macOS: the same deployment target as the app (CMakePresets.json, macos-release), so the library does not raise the minimum macOS.
if [[ "$(uname -s)" == Darwin && -z "${MACOSX_DEPLOYMENT_TARGET:-}" ]]; then
  MACOSX_DEPLOYMENT_TARGET="$(sed -n 's/.*"CMAKE_OSX_DEPLOYMENT_TARGET": *"\([0-9.]*\)".*/\1/p' "$(dirname "$0")/../../CMakePresets.json" | head -1)"
  export MACOSX_DEPLOYMENT_TARGET
fi
[[ "$(uname -s)" == Linux ]] && extra+=(-DLIBSECRET_SUPPORT=ON)
cmake -S "$src/qtkeychain" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_WITH_QT6=ON \
  -DBUILD_TEST_APPLICATION=OFF -DBUILD_TRANSLATIONS=OFF -DCMAKE_INSTALL_PREFIX="$prefix" ${extra[@]+"${extra[@]}"}
cmake --build "$src/build"
cmake --install "$src/build"
