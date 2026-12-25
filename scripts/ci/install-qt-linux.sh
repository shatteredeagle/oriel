#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Official Qt binaries (an LGPL FFmpeg inside Qt Multimedia) plus QtKeychain built against them, for the AppImage.
# The distro Qt links a GPL FFmpeg, which packaging/check-ffmpeg-license.sh refuses to bundle (docs/licensing.md).
# Idempotent: installs to $ORIEL_QT_DIR (default ~/Qt-ci, separate from the Android kits in ~/Qt) only when missing.
#   scripts/ci/install-qt-linux.sh            prints the two lines to eval:   eval "$(scripts/ci/install-qt-linux.sh)"
# Needs python3 (an aqtinstall venv is made in ~/.cache/aqtvenv-<version>) and libsecret/pkg-config for QtKeychain.
set -euo pipefail
qt_ver="${QT_VERSION:-6.12.1}"
root="${ORIEL_QT_DIR:-$HOME/Qt-ci}"
qt="$root/$qt_ver/gcc_64"
kc="$root/qtkeychain-0.15.0-qt$qt_ver"
aqt_ver="3.3.0"   # pinned: the installer that downloads the Qt we ship
aqt_venv="$HOME/.cache/aqtvenv-$aqt_ver"
here="$(cd "$(dirname "$0")" && pwd)"
if [ ! -x "$qt/bin/qmake6" ] && [ ! -x "$qt/bin/qmake" ]; then
  [ -x "$aqt_venv/bin/aqt" ] || { python3 -m venv "$aqt_venv" && "$aqt_venv/bin/pip" install -q "aqtinstall==$aqt_ver"; } >&2
  nice -n 19 "$aqt_venv/bin/aqt" install-qt linux desktop "$qt_ver" linux_gcc_64 \
    -m qtmultimedia qtwebsockets qtimageformats qtspeech qtshadertools -O "$root" >&2
fi
if [ ! -d "$kc" ]; then
  CMAKE_PREFIX_PATH="$qt" nice -n 19 "$here/build-qtkeychain.sh" "$kc" >&2
fi
echo "export CMAKE_PREFIX_PATH='$qt:$kc'"
# no LD_LIBRARY_PATH on purpose: it breaks the AppImage helper binaries (linuxdeploy plugin exits 255), and the build
# finds QtKeychain through CMAKE_PREFIX_PATH / RUNPATH
echo "export PATH='$qt/bin:'\"\$PATH\""
