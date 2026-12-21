#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds QtKeychain (Qt6 flavour) against the Qt in CMAKE_PREFIX_PATH and installs it to $1.
# Used by CI on Linux and Windows (git bash), where no package matches the Qt version from install-qt-action.
# Usage: scripts/ci/build-qtkeychain.sh <install-prefix> [tag]
set -euo pipefail
prefix="${1:?install prefix}"; tag="${2:-0.15.0}"
src="$(mktemp -d)"
git clone --depth 1 --branch "$tag" https://github.com/frankosterfeld/qtkeychain.git "$src/qtkeychain"
extra=()
[[ "$(uname -s)" == Linux ]] && extra+=(-DLIBSECRET_SUPPORT=ON)
cmake -S "$src/qtkeychain" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_WITH_QT6=ON \
  -DBUILD_TEST_APPLICATION=OFF -DBUILD_TRANSLATIONS=OFF -DCMAKE_INSTALL_PREFIX="$prefix" "${extra[@]}"
cmake --build "$src/build"
cmake --install "$src/build"
