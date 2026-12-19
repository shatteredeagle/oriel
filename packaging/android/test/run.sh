#!/bin/sh
# Compile and run the pure-Java logic tests with a plain JDK (no Android SDK needed).
set -e
here=$(cd "$(dirname "$0")" && pwd)
src="$here/../src/org/oriel"
out=${1:-$(mktemp -d)}
javac -d "$out" "$src/ChapterTimeline.java" "$src/UrlAuth.java" "$src/ActionLogic.java" "$here"/OrielLogicTest.java
java -cp "$out" OrielLogicTest
javac -d "$out" "$src/auto/MiniJson.java" "$src/auto/BrowseSnapshot.java" "$src/auto/BrowseLogic.java" \
    "$src/auto/SnapshotStore.java" "$src/auto/SessionProbe.java" "$here"/AutoLogicTest.java
java -cp "$out" AutoLogicTest
javac -d "$out" "$src/auto/MiniJson.java" "$src/auto/DownloadLogic.java" "$here"/DownloadLogicTest.java
java -cp "$out" DownloadLogicTest
