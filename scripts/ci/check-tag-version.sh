#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Release guard: the tag (vX.Y.Z or vX.Y.Z-pre) must match project(oriel VERSION X.Y.Z) in CMakeLists.txt
# and CHANGELOG.md must have notes for it (docs/releasing.md).
# Usage: scripts/ci/check-tag-version.sh v0.2.0     Prints the version (without v) on success.
set -euo pipefail
tag="${1:?usage: check-tag-version.sh <tag>}"
cd "$(dirname "$0")/../.."
cmake_ver="$(sed -n 's/^project(oriel VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
ver="${tag#v}"
core="${ver%%-*}"
[[ "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]] || { echo "tag '$tag' is not vX.Y.Z[-pre]" >&2; exit 1; }
[[ "$core" == "$cmake_ver" ]] || { echo "tag $tag does not match CMakeLists.txt version $cmake_ver (docs/releasing.md)" >&2; exit 1; }
scripts/release-notes.sh "$ver" >/dev/null || { echo "CHANGELOG.md has no notes for $ver" >&2; exit 1; }
echo "$ver"
