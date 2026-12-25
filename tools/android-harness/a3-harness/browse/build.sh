#!/bin/bash
# SPDX-License-Identifier: MIT
# Builds the throwaway browse harness APK with javac + d8 + aapt2 + apksigner (no Gradle, framework classes only).
set -e
here=$(cd "$(dirname "$0")" && pwd)
SDK=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}
BT=$SDK/build-tools/36.1.0
AJ=$SDK/platforms/android-36/android.jar
out=${1:-/tmp/a3-harness-out}
KS=${KS:-$HOME/.cache/a3-harness-debug.keystore}
rm -rf "$out"; mkdir -p "$out/classes" "$out/dex"
G=$HOME/.gradle/caches
CP=$(find $G/9.5.1/transforms -name "media3-common-1.11.1-runtime.jar" | head -1):$(find $G/9.5.1/transforms -name "media3-session-1.11.1-runtime.jar" | head -1):$(find $G/modules-2 -name "guava-33.3.1-android.jar" | head -1):$(find $G/modules-2 -name "failureaccess-1.0.2.jar" | head -1):$(find $G/modules-2 -name "annotation-jvm-1.9.1.jar" | head -1):$(find $G/9.5.1/transforms -name "core-1.17.0-runtime.jar" | head -1):$(find $G/9.5.1/transforms -name "media-1.7.0-runtime.jar" | head -1):$(find $G/modules-2 -name "collection-jvm-1.4.2.jar" | head -1):$(find $G/modules-2 -name "kotlin-stdlib-2.2.21.jar" | head -1)
javac -source 17 -target 17 -cp "$AJ:$CP" -d "$out/classes" "$here"/src/org/oriel/a3harness/*.java 2>&1 | grep -v "^warning\|^Note" || true
"$BT/d8" --lib "$AJ" --min-api 28 --output "$out/dex" $(find "$out/classes" -name '*.class') ${CP//:/ }
"$BT/aapt2" link -o "$out/base.apk" -I "$AJ" --manifest "$here/AndroidManifest.xml" --min-sdk-version 28 --target-sdk-version 34
(cd "$out/dex" && zip -q -j "$out/base.apk" classes.dex)
[ -f "$KS" ] || keytool -genkeypair -keystore "$KS" -storepass android -keypass android -alias k -keyalg RSA -keysize 2048 -validity 3650 -dname "CN=a3 harness" >/dev/null 2>&1
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:android --key-pass pass:android --out "$out/a3harness.apk" "$out/base.apk"
echo "$out/a3harness.apk"
