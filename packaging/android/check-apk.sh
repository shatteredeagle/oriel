#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Checks a built APK without installing it (R3B-7): `aapt2 dump badging` must give the package, versionName and versionCode of
# the release (versionCode = major*10000 + minor*100 + patch, cmake/OrielVersion.cmake), minSdkVersion 28 and arm64-v8a as the
# only native code; the native libraries the app needs (the app library, Qt's Android plugin, OpenSSL for TLS) must be inside;
# `apksigner verify` must pass and its certificate fingerprint is printed (EXPECT_CERT_SHA256=<hex> makes a mismatch fatal).
# Usage: packaging/android/check-apk.sh <file.apk> <version>       Needs the Android SDK build-tools (ANDROID_SDK_ROOT).
#        ABI=x86_64 checks an emulator APK instead (default arm64-v8a).
set -uo pipefail
apk="${1:?usage: check-apk.sh file.apk version}"; version="${2:?usage: check-apk.sh file.apk version}"; version="${version#v}"
sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
bt="$(ls -d "$sdk"/build-tools/*/ 2>/dev/null | sort -V | tail -1)"; bt="${bt%/}"
[[ -x "$bt/aapt2" && -x "$bt/apksigner" ]] || { echo "check-apk: aapt2/apksigner not found under $sdk/build-tools" >&2; exit 2; }
abi="${ABI:-arm64-v8a}"; fail=0
core="${version%%[-+]*}"; IFS=. read -r ma mi pa <<<"$core"
code=$(( ma*10000 + mi*100 + pa ))
badge="$("$bt/aapt2" dump badging "$apk" 2>&1)" || { echo "check-apk FAIL: aapt2 cannot read $apk"; echo "$badge" | head -5; exit 1; }
pkgline="$(grep -m1 '^package:' <<<"$badge")"
want() { # description, pattern
  if grep -qE "$2" <<<"$badge"; then echo "check-apk: ok  $1"; else echo "check-apk FAIL: $1 (wanted /$2/)"; fail=1; fi
}
echo "check-apk: $pkgline"
want "package org.oriel.client" "^package: name='org\.oriel\.client'"
want "versionCode $code" "versionCode='$code'"
want "versionName $core" "versionName='$core([-+][^']*)?'"
want "minSdkVersion 28" "^minSdkVersion:'28'"
want "native-code is $abi only" "^native-code: '$abi'$"
libs="$(unzip -Z1 "$apk" 'lib/*' 2>/dev/null)"
for l in lib/$abi/liboriel_$abi.so lib/$abi/libplugins_platforms_qtforandroid_$abi.so lib/$abi/libssl_3.so lib/$abi/libcrypto_3.so; do
  grep -qx "$l" <<<"$libs" && echo "check-apk: ok  $l" || { echo "check-apk FAIL: $l is not in the APK"; fail=1; }
done
if grep -vqE "^lib/$abi/" <<<"$libs"; then echo "check-apk FAIL: native libraries for another ABI:"; grep -vE "^lib/$abi/" <<<"$libs" | head -3; fail=1; fi
sig="$("$bt/apksigner" verify --verbose --print-certs "$apk" 2>&1)"; rc=$?
if [[ $rc -ne 0 ]]; then echo "check-apk FAIL: apksigner verify failed:"; echo "$sig" | head -5; fail=1
else
  echo "check-apk: ok  apksigner verify ($(grep -oE 'v[0-9.]+ scheme \(APK Signature Scheme v[0-9]\): true|Verified using v[0-9]+ scheme[^:]*: true' <<<"$sig" | tr '\n' ' '))"
  fp="$(sed -n 's/^Signer #1 certificate SHA-256 digest: //p' <<<"$sig" | head -1)"
  echo "check-apk: signer certificate SHA-256 $fp"
  if [[ -n "${EXPECT_CERT_SHA256:-}" && "$fp" != "${EXPECT_CERT_SHA256,,}" ]]; then echo "check-apk FAIL: signer is not the expected key"; fail=1; fi
fi
(( fail )) && { echo "check-apk: FAILED"; exit 1; }
echo "check-apk: OK"
