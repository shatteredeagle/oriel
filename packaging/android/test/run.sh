#!/bin/sh
# SPDX-License-Identifier: MIT
# Compile and run the pure-Java logic tests with a plain JDK (no Android SDK needed).
set -e
here=$(cd "$(dirname "$0")" && pwd)
src="$here/../src/org/oriel"
out=${1:-$(mktemp -d)}
javac -d "$out" "$src/ChapterTimeline.java" "$src/UrlAuth.java" "$src/ActionLogic.java" "$src/SigFormat.java" "$here"/OrielLogicTest.java
java -cp "$out" OrielLogicTest
javac -d "$out" "$src/SigFormat.java" "$here"/SigFormatTest.java
java -cp "$out" SigFormatTest
javac -d "$out" "$src/auto/MiniJson.java" "$src/auto/BrowseSnapshot.java" "$src/auto/BrowseLogic.java" \
    "$src/auto/SnapshotStore.java" "$src/auto/SessionProbe.java" "$here"/AutoLogicTest.java
java -cp "$out" AutoLogicTest
javac -d "$out" "$src/auto/MiniJson.java" "$src/auto/DownloadLogic.java" "$here"/DownloadLogicTest.java
java -cp "$out" DownloadLogicTest
# OrielLog / StallDetector: android.jar only supplies the class signatures (Log, Context); the calls that need a device are guarded.
if [ -z "$ANDROID_JAR" ]; then
    ANDROID_JAR=$(ls -d "${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Android/Sdk}}"/platforms/android-*/android.jar 2>/dev/null | sort -V | tail -1)
fi
if [ -n "$ANDROID_JAR" ] && [ -f "$ANDROID_JAR" ]; then
    javac -cp "$ANDROID_JAR" -d "$out" "$src/OrielLog.java" "$src/StallDetector.java" "$here"/LogTest.java
    java -cp "$out:$ANDROID_JAR" org.oriel.LogTest
else
    echo "LogTest skipped: no android.jar (set ANDROID_JAR)"
fi
javac -d "$out" "$src/UnplugSetting.java" "$here"/UnplugSettingTest.java
java -cp "$out" org.oriel.UnplugSettingTest
javac -d "$out" "$src/core/VaultErrors.java" "$here"/VaultErrorsTest.java
java -cp "$out" org.oriel.core.VaultErrorsTest
javac -d "$out" "$src/AccessPolicy.java" "$here"/AccessPolicyTest.java
java -cp "$out" org.oriel.AccessPolicyTest
javac -d "$out" "$here"/ApiLevelLintTest.java
java -cp "$out" org.oriel.ApiLevelLintTest "$here/../src"
javac -d "$out" "$src/core/Streams.java" "$here"/StreamsTest.java
java -cp "$out" org.oriel.core.StreamsTest
javac -d "$out" "$src/SafeHttp.java" "$here"/SafeHttpTest.java
java -cp "$out" org.oriel.SafeHttpTest
javac -d "$out" "$src/RequestProps.java" "$here"/RequestPropsTest.java
java -cp "$out" org.oriel.RequestPropsTest
javac -d "$out" "$src/AccessPolicy.java" "$here"/ManifestQueriesTest.java
java -cp "$out" org.oriel.ManifestQueriesTest "$here/../AndroidManifest.xml"
javac -d "$out" "$src/AccessPolicy.java" "$src/UpdateLogic.java" "$here"/UpdateLogicTest.java
java -cp "$out" org.oriel.UpdateLogicTest
javac -d "$out" "$src/EqSpec.java" "$src/EqDsp.java" "$here"/EqDspTest.java
java -cp "$out" org.oriel.EqDspTest "$src"
