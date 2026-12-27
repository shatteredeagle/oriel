#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# macOS dmg for a release against Qt's official macOS binaries (aqtinstall 3.3.0 into ~/Qt-ci, QtKeychain from the pinned commit),
# ad-hoc signed, NOT notarized, renamed *-unsigned.dmg. Output in dist/.
#   scripts/ci/dmg.sh <version>
# packaging/macos/check-dmg.sh (mount, codesign, minos, offscreen start) always runs; SKIP_SMOKE=1 skips only the real-window smoke
# test, which needs a window server.
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:?usage: dmg.sh <version>}"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH" SKIP_SMOKE="${SKIP_SMOKE:-1}"
command -v dmgbuild >/dev/null || { python3 -m venv ~/.cache/oriel-dmgvenv && ~/.cache/oriel-dmgvenv/bin/pip install -q dmgbuild==1.6.7 && export PATH="$HOME/.cache/oriel-dmgvenv/bin:$PATH"; }
eval "$(scripts/ci/install-qt-macos.sh)"
export QTKEYCHAIN_ROOT="${CMAKE_PREFIX_PATH#*:}"
rm -rf dist
packaging/macos/build-dmg.sh "$version"
cd dist
for f in *.dmg; do mv "$f" "${f%.dmg}-unsigned.dmg"; done
ls -la
