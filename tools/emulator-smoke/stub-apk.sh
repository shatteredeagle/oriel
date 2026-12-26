#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Builds a code-less stub APK with a given package name, signed with a throw-away key (not Google's). The smoke test installs one under a
# package name on AccessPolicy.ALLOWED_PACKAGES to prove a sideloaded app cannot borrow the name (R3S-15).
#   stub-apk.sh <package> <out.apk> [keystore]      prints the SHA-256 of the signing certificate on its last line
set -euo pipefail
pkg=${1:?package}; out=${2:?out.apk}
SDK=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}
BT=${ORIEL_BUILD_TOOLS:-$(ls -d "$SDK"/build-tools/*/ | sort -V | tail -1)}
JAR=$(ls -d "$SDK"/platforms/android-*/android.jar | sort -V | tail -1)
KS=${3:-${ORIEL_EMU_CACHE:-$HOME/.cache/oriel-emu}/stub.keystore}
JAVA=${ORIEL_JAVA_HOME:-$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2}
[ -x "$JAVA/bin/keytool" ] || JAVA=$(dirname "$(dirname "$(readlink -f "$(command -v keytool)")")")
work=$(mktemp -d "${TMPDIR:-$HOME/.cache}/stubapk.XXXXXX"); trap 'rm -rf "$work"' EXIT
mkdir -p "$(dirname "$KS")"
[ -f "$KS" ] || "$JAVA/bin/keytool" -genkeypair -keystore "$KS" -storepass stubpass -keypass stubpass -alias stub -dname "CN=stub" -keyalg RSA -keysize 2048 -validity 3650 >/dev/null 2>&1
cat > "$work/AndroidManifest.xml" <<M
<?xml version="1.0" encoding="utf-8"?>
<manifest xmlns:android="http://schemas.android.com/apk/res/android" package="$pkg" android:versionCode="1" android:versionName="1">
    <uses-sdk android:minSdkVersion="28" android:targetSdkVersion="28"/>
    <application android:label="stub" android:hasCode="false"/>
</manifest>
M
"$BT/aapt2" link -o "$work/u.apk" --manifest "$work/AndroidManifest.xml" -I "$JAR" >/dev/null
"$BT/zipalign" -f 4 "$work/u.apk" "$work/a.apk"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:stubpass --key-pass pass:stubpass --out "$out" "$work/a.apk"
"$BT/apksigner" verify --print-certs "$out" | sed -n 's/.*certificate SHA-256 digest: //p' | head -1
