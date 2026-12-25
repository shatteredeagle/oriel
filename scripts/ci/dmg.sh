#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# macOS dmg for a release (Homebrew Qt, ad-hoc signed, NOT notarized), renamed *-unsigned.dmg. Output in dist/.
#   scripts/ci/dmg.sh <version>
# SKIP_SMOKE=1 because the smoke test needs a window server and the runner is a background agent (docs/ci.md).
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:?usage: dmg.sh <version>}"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH" QT_ROOT="${QT_ROOT:-/opt/homebrew}" SKIP_SMOKE="${SKIP_SMOKE:-1}"
rm -rf dist
packaging/macos/build-dmg.sh "$version"
cd dist
for f in *.dmg; do mv "$f" "${f%.dmg}-unsigned.dmg"; done
ls -la
