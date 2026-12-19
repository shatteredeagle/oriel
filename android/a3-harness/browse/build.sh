#!/bin/bash
# Builds the throwaway browse harness APK with javac + d8 + aapt2 + apksigner (no Gradle, framework classes only).
set -e
here=$(cd "$(dirname "$0")" && pwd)
SDK=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}
BT=$SDK/build-tools/36.1.0
AJ=$SDK/platforms/android-36/android.jar
out=${1:-/tmp/a3-harness-out}
rm -rf "$out"; mkdir -p "$out/classes" "$out/dex"
javac -source 17 -target 17 -cp "$AJ" -d "$out/classes" "$here"/src/org/oriel/a3harness/*.java 2>&1 | grep -v "^warning\|^Note" || true
"$BT/d8" --lib "$AJ" --min-api 28 --output "$out/dex" $(find "$out/classes" -name '*.class')
"$BT/aapt2" link -o "$out/base.apk" -I "$AJ" --manifest "$here/AndroidManifest.xml" --min-sdk-version 28 --target-sdk-version 34
(cd "$out/dex" && zip -q -j "$out/base.apk" classes.dex)
[ -f "$out/debug.keystore" ] || keytool -genkeypair -keystore "$out/debug.keystore" -storepass android -keypass android -alias k -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=a3 harness" >/dev/null 2>&1
"$BT/apksigner" sign --ks "$out/debug.keystore" --ks-pass pass:android --key-pass pass:android --out "$out/a3harness.apk" "$out/base.apk"
echo "$out/a3harness.apk"
