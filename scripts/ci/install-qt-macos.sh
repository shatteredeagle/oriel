#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Official Qt binaries for macOS (not Homebrew's, whose bottles carry the minimum macOS of the machine that poured them),
# plus QtKeychain built against them with the same deployment target, for the dmg. Same pins as install-qt-linux.sh.
# Idempotent: installs to $ORIEL_QT_DIR (default ~/Qt-ci) only when missing.
#   eval "$(scripts/ci/install-qt-macos.sh)"      exports QT_ROOT, MACOSX_DEPLOYMENT_TARGET, CMAKE_PREFIX_PATH and PATH
set -euo pipefail
qt_ver="${QT_VERSION:-6.12.1}"
root="${ORIEL_QT_DIR:-$HOME/Qt-ci}"
qt="$root/$qt_ver/macos"
kc="$root/qtkeychain-0.15.0-qt$qt_ver-macos"
aqt_ver="3.3.0"   # pinned: the installer that downloads the Qt we ship (same as install-qt-linux.sh)
aqt_venv="$HOME/.cache/aqtvenv-$aqt_ver"
here="$(cd "$(dirname "$0")" && pwd)"
# One deployment target for QtKeychain and the app: the macos-release preset's.
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-$(sed -n 's/.*"CMAKE_OSX_DEPLOYMENT_TARGET": *"\([0-9.]*\)".*/\1/p' "$here/../../CMakePresets.json" | head -1)}"
if [ ! -x "$qt/bin/qmake6" ] && [ ! -x "$qt/bin/qmake" ]; then
  [ -x "$aqt_venv/bin/aqt" ] || { python3 -m venv "$aqt_venv" && "$aqt_venv/bin/pip" install -q "aqtinstall==$aqt_ver"; } >&2
  nice -n 19 "$aqt_venv/bin/aqt" install-qt mac desktop "$qt_ver" clang_64 \
    -m qtmultimedia qtwebsockets qtimageformats qtspeech qtshadertools -O "$root" >&2
fi
if [ ! -d "$kc" ]; then
  CMAKE_PREFIX_PATH="$qt" nice -n 19 "$here/build-qtkeychain.sh" "$kc" >&2
fi
echo "export QT_ROOT='$qt' MACOSX_DEPLOYMENT_TARGET='$MACOSX_DEPLOYMENT_TARGET'"
echo "export CMAKE_PREFIX_PATH='$qt:$kc'"
echo "export PATH='$qt/bin:'\"\$PATH\""
