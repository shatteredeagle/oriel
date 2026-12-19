#!/bin/sh
# Compile and run the pure-Java logic test with a plain JDK (no Android SDK needed).
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=${1:-$(mktemp -d)}
javac -d "$out" "$here"/../src/org/oriel/ChapterTimeline.java "$here"/../src/org/oriel/UrlAuth.java "$here"/../src/org/oriel/ActionLogic.java "$here"/OrielLogicTest.java
java -cp "$out" OrielLogicTest
