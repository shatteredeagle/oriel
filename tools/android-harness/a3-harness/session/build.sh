#!/bin/sh
# SPDX-License-Identifier: MIT
# Builds the throwaway session probe without Gradle (aapt2 + javac + d8 + apksigner). Output: $OUT/probe.apk
set -e
SDK=${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}; BT=$SDK/build-tools/36.1.0; JAR=$SDK/platforms/android-36/android.jar
here=$(cd "$(dirname "$0")" && pwd); OUT=${1:-/tmp/a3probe}; mkdir -p $OUT/classes
javac -source 17 -target 17 -cp $JAR -d $OUT/classes $here/src/org/oriel/a3probe/*.java 2>&1 | grep -v "^Note\|warning" || true
$BT/d8 --lib $JAR --output $OUT $OUT/classes/org/oriel/a3probe/*.class
$BT/aapt2 link -o $OUT/base.apk -I $JAR --manifest $here/AndroidManifest.xml
(cd $OUT && zip -q -j base.apk classes.dex)
$BT/zipalign -f 4 $OUT/base.apk $OUT/aligned.apk
[ -f $OUT/debug.keystore ] || keytool -genkeypair -keystore $OUT/debug.keystore -storepass android -keypass android -alias k -keyalg RSA -keysize 2048 -validity 3650 -dname CN=a3probe >/dev/null 2>&1
$BT/apksigner sign --ks $OUT/debug.keystore --ks-pass pass:android --out $OUT/probe.apk $OUT/aligned.apk
echo $OUT/probe.apk
