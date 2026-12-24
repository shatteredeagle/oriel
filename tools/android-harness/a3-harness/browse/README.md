# A3a browse harness (throwaway)

A tiny APK (`org.oriel.a3harness`, no UI) that talks to `org.oriel.client`'s `PlaybackService` as a car would: a framework `MediaBrowser`/`MediaController` (what Android Auto uses) and a Media3 `MediaBrowser` (search, play requests with a search query, resume). No Gradle: `build.sh` uses javac, d8, aapt2 and apksigner from the SDK and the Media3 jars from the Gradle cache (the key goes to `~/.cache/a3-harness-debug.keystore`).

    ANDROID_SDK_ROOT=~/Android/Sdk JAVA_HOME=<jdk with javac> tools/android-harness/a3-harness/browse/build.sh   # -> /tmp/a3-harness-out/a3harness.apk
    adb -s <serial> install -r /tmp/a3-harness-out/a3harness.apk
    adb -s <serial> shell am start-foreground-service -n org.oriel.client/org.oriel.PlaybackService   # as docs/build-android.md
    adb -s <serial> shell am broadcast -n org.oriel.a3harness/.Cmd --es op browse
    adb -s <serial> logcat -d | grep ORIELA3      # PASS / FAIL / INFO lines, DONE op pass=N fail=M

Ops: `browse`, `hints` (`--ei limit N --ez offline true --ez recent true`), `item --es id <id>`, `playsearch|playid` (framework client), `m3search --es q <text>`, `m3playsearch --es q <text|EMPTY>`, `m3playid --es id <id>`, `m3resume` (stop the player first), `pause`, `state`. `--ez expectfail true` inverts a check. On Samsung phones `am force-stop org.oriel.a3harness` before each broadcast (the frozen process does not receive it). The play ops start audio: they pause again at the end, but use a throwaway book. Debug builds of the app accept `org.oriel.*` callers (`LibraryCallback.allowed`).
