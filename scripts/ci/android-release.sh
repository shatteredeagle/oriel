#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Release APK + AAB into dist/. Upload-key builds are plain oriel-<v>-android-arm64.apk; throw-away-key builds end in -debug-signed. Wraps scripts/build-android-release.sh.
#   scripts/ci/android-release.sh <version> [build-dir]
# Signing: the upload key from ~/.oriel/keystore.properties (or $ORIEL_KEYSTORE_PROPERTIES / ORIEL_KEYSTORE_* variables,
# docs/play/signing.md) when it exists on this host, otherwise a throw-away key (ORIEL_DEBUG_SIGN_AAB=1) and file names
# ending in -debug-signed. The key and its passwords are never printed or copied.
set -euo pipefail
cd "$(dirname "$0")/../.."
version="${1:?usage: android-release.sh <version> [build-dir]}"; version="${version#v}"
build="$(realpath -m "${2:-build/android-release}")"   # absolute: Gradle resolves the throw-away keystore path from another directory
props="${ORIEL_KEYSTORE_PROPERTIES:-$HOME/.oriel/keystore.properties}"
if [ -f "$props" ] || [ -n "${ORIEL_KEYSTORE_FILE:-}" ]; then
  mode=upload-key; suffix=""
  # the properties file names the keystore; check that it exists without reading the secrets
  if [ -f "$props" ]; then
    ks="$(sed -n 's/^storeFile=//p' "$props" | head -1)"
    [ -f "${ks/#\~/$HOME}" ] || { echo "keystore.properties points at a missing storeFile" >&2; exit 1; }
  fi
else
  mode=debug-signed; suffix="-debug-signed"
  export ORIEL_DEBUG_SIGN_AAB=1
  echo "NOTICE: no upload keystore on this host: APK and AAB are signed with a throw-away key (not for Play)."
fi
echo "signing mode: $mode"
# TLS library: OpenSSL 3.5 built from the pinned official tarball (the KDAB prebuilts in ~/Android/openssl3 are 3.1.8, out of support).
if [ -z "${ABP_ANDROID_OPENSSL_DIR:-}" ]; then
  ABP_ANDROID_OPENSSL_DIR="$HOME/Android/openssl-3.5"
  ANDROID_NDK_ROOT="${ANDROID_NDK_ROOT:-$HOME/Android/Sdk/ndk/30.0.16248370}" scripts/ci/build-android-openssl.sh "$ABP_ANDROID_OPENSSL_DIR"
fi
export ABP_ANDROID_OPENSSL_DIR
JOBS="${JOBS:-4}" scripts/build-android-release.sh "$build"
out="$build/android-build/build/outputs"
mkdir -p dist
apk="$(find "$out/apk/release" -name '*.apk' | head -1)"
cp "$apk" "dist/oriel-$version-android-arm64$suffix.apk"
packaging/android/check-apk.sh "dist/oriel-$version-android-arm64$suffix.apk" "$version"   # R3B-7: badging, native libs, signature
cp "$out/bundle/release/android-build-release.aab" "dist/oriel-$version-android$suffix.aab"
ls -l dist
