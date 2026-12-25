#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# AppImage for a release, built against Qt's official binaries (the distro Qt bundles a GPL FFmpeg that the licence
# check refuses). Output: dist/oriel-<version>-x86_64.AppImage.
#   scripts/ci/appimage.sh <version>
# NO_STRIP: linuxdeploy's bundled `strip` is too old for the .relr.dyn sections of a current distro's libraries.
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:?usage: appimage.sh <version>}"
eval "$(scripts/ci/install-qt-linux.sh)"
export NO_STRIP=1 JOBS="${JOBS:-4}"
rm -rf build/release build/AppDir
packaging/linux/build-appimage.sh "$version"
