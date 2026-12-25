#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# OpenSSL 3.5 (long-term support branch, supported until April 2030) for the Android APK, built from the official source
# tarball with the NDK. Replaces the prebuilt OpenSSL 3.1.8 binaries of KDAB/android_openssl (3.1 is out of support).
# Output: <out>/arm64-v8a/libssl_3.so and libcrypto_3.so (the names Qt Network loads), <out>/OPENSSL_VERSION.
#   scripts/ci/build-android-openssl.sh <out-dir>
# Needs ANDROID_NDK_ROOT (or ANDROID_NDK_HOME), perl, make, patchelf. Idempotent: does nothing when <out> already holds this version.
# To update: change OPENSSL_VERSION and OPENSSL_SHA256 together (hash from the .sha256 file next to the release tarball on
# https://github.com/openssl/openssl/releases) and update THIRD-PARTY-NOTICES.md; docs/releasing.md lists this pin in the checklist.
set -euo pipefail
OPENSSL_VERSION="3.5.10"
OPENSSL_SHA256="809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03"
out="$(realpath -m "${1:?usage: build-android-openssl.sh <out-dir>}")"
ndk="${ANDROID_NDK_ROOT:-${ANDROID_NDK_HOME:-}}"
[[ -d "$ndk" ]] || { echo "ERROR: set ANDROID_NDK_ROOT" >&2; exit 1; }
if [[ "$(cat "$out/OPENSSL_VERSION" 2>/dev/null || true)" == "$OPENSSL_VERSION" && -f "$out/arm64-v8a/libssl_3.so" && -f "$out/arm64-v8a/libcrypto_3.so" ]]; then
  echo "OpenSSL $OPENSSL_VERSION already in $out"; exit 0
fi
work="$(mktemp -d)"; trap 'rm -rf "$work"' EXIT
curl -fsSL -o "$work/openssl.tar.gz" "https://github.com/openssl/openssl/releases/download/openssl-$OPENSSL_VERSION/openssl-$OPENSSL_VERSION.tar.gz"
echo "$OPENSSL_SHA256  $work/openssl.tar.gz" | sha256sum -c - >/dev/null || { echo "ERROR: openssl-$OPENSSL_VERSION.tar.gz does not match the pinned SHA-256" >&2; exit 1; }
tar -xzf "$work/openssl.tar.gz" -C "$work"
host="$(ls "$ndk/toolchains/llvm/prebuilt")"
bin="$ndk/toolchains/llvm/prebuilt/$host/bin"
export ANDROID_NDK_ROOT="$ndk" PATH="$bin:$PATH"
cd "$work/openssl-$OPENSSL_VERSION"
# API 28 = the app's minSdk. 16 KB pages (Android 15+ devices). No engines/tests/apps: the app only needs the libraries.
./Configure android-arm64 -D__ANDROID_API__=28 shared no-tests no-apps no-docs no-ssl3 no-comp no-legacy no-engine \
  "-Wl,-z,max-page-size=16384" --prefix=/usr/local >/dev/null
make -j"${JOBS:-4}" build_libs >/dev/null
# Qt loads libssl_3.so / libcrypto_3.so: rename the sonames and the dependency between them to match.
mkdir -p "$out/arm64-v8a"
cp -L libcrypto.so "$out/arm64-v8a/libcrypto_3.so"; cp -L libssl.so "$out/arm64-v8a/libssl_3.so"
patchelf --set-soname libcrypto_3.so "$out/arm64-v8a/libcrypto_3.so"
patchelf --set-soname libssl_3.so "$out/arm64-v8a/libssl_3.so"
patchelf --replace-needed libcrypto.so libcrypto_3.so "$out/arm64-v8a/libssl_3.so"
"$bin/llvm-strip" --strip-unneeded "$out/arm64-v8a/libssl_3.so" "$out/arm64-v8a/libcrypto_3.so"
echo "$OPENSSL_VERSION" > "$out/OPENSSL_VERSION"
echo "built OpenSSL $OPENSSL_VERSION into $out"
