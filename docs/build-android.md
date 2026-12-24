# Building Oriel for Android

Verified 2026-12-18 on Orion (EndeavourOS, x86_64) for arm64-v8a (a Samsung S26 Ultra, Android 17) and x86_64 (emulator, Android 14). No secrets in this file. Toolchain install (Qt 6.12.1 kits, NDK r30, JDK, OpenSSL 3): `docs/mobile/a0-setup.md`.

## Environment

    export ANDROID_SDK_ROOT=$HOME/Android/Sdk ANDROID_HOME=$ANDROID_SDK_ROOT
    export ANDROID_NDK_ROOT=$ANDROID_SDK_ROOT/ndk/30.0.16248370
    export JAVA_HOME=$HOME/.gradle/jdks/eclipse_adoptium-21-amd64-linux.2     # a JDK with javac, not a JRE
    export PATH=$JAVA_HOME/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH

## Debug APK (arm64, for a phone)

    Q=~/Qt/6.12.1
    $Q/android_arm64_v8a/bin/qt-cmake -S . -B /tmp/oriel-build-arm64 -G Ninja \
        -DQT_HOST_PATH=$Q/gcc_64 -DANDROID_SDK_ROOT=$ANDROID_SDK_ROOT -DANDROID_NDK_ROOT=$ANDROID_NDK_ROOT \
        -DCMAKE_BUILD_TYPE=Debug -DABP_BUILD_TESTS=OFF -DABP_ANDROID_OPENSSL_DIR=$HOME/Android/openssl3
    nice -n 19 ninja -C /tmp/oriel-build-arm64 -j3 apk
    # -> /tmp/oriel-build-arm64/android-build/build/outputs/apk/debug/android-build-debug.apk (about 105 MB debug)

For the emulator use `android_x86_64/bin/qt-cmake` and a second build directory. `-DABP_DEV_TOKEN=ON` adds the debug-only test hooks below; leave it off for anything you give to a person.

    adb -s <serial> install -r <apk>
    adb -s <serial> shell pm grant org.oriel.client android.permission.POST_NOTIFICATIONS   # optional, the app asks itself

Application id `org.oriel.client`. Gradle needs a JDK with `javac` (the system OpenJDK here is a JRE) and takes about 40 s on first use, 5 s afterwards.

## Release APK and AAB

    scripts/build-android-release.sh /tmp/oriel-release    # arm64-v8a, ORIEL_RELEASE=ON: release APK + bundleRelease AAB

Outputs are under `<build>/android-build/build/outputs/{apk,bundle}/release/`. They are signed with the upload key when `~/.oriel/keystore.properties` or the `ORIEL_KEYSTORE_*` variables exist, unsigned otherwise; `ORIEL_DEBUG_SIGN_AAB=1` signs with a throw-away key to prove the AAB path. How to create the keystore: [play/signing.md](play/signing.md). Release checklist, permissions, foreground service declarations and R8: [play/release-readiness.md](play/release-readiness.md). Play Store material: [play/](play/README.md).

## Version

`versionName` and `versionCode` in the manifest come from the CMake project version (`QT_ANDROID_VERSION_NAME`, `QT_ANDROID_VERSION_CODE`): `versionName` is the full version (`0.2.0+a1b2c3d` on a dev build, `0.2.0` with `-DORIEL_RELEASE=ON`), `versionCode` is `major*10000 + minor*100 + patch` (0.2.0 is 200). Rules and release steps: [releasing.md](releasing.md). Check an APK with `aapt dump badging oriel.apk | head -1`.

## What is in the APK

One native library (`liboriel_<abi>.so`), two processes, started by the manifest in `packaging/android/AndroidManifest.xml`:

| Process | Components | `main()` branch |
|---|---|---|
| main (UI) | `QtActivity` | no `-service` argument: `QGuiApplication`, `RemoteAppContext`/`CoreClient`, the QML shell. Never a core: no `OrielCore`, no writer lock, no audio progress writes |
| `:core` | `org.oriel.core.CoreService` (Qt, argument `-service`) and `org.oriel.PlaybackService` (Media3) | `-service`: `abp::android::runServiceMain`: plain `QCoreApplication`, `OrielCore` with `Media3AudioOutput`, `AndroidMediaSession` and the Keystore token store, then `CoreServer` on the socket below |

Socket: `<Context.getFilesDir()>/core.sock` (`/data/user/0/org.oriel.client/files/core.sock`). `filesDir` is mode 0700 for the app's uid and the same path in both processes; the path is far below the 108 byte `sun_path` limit; the cache dir (used by the A0 spike) also works but is cleared by the system. The core process listens (`CoreServer::listen` removes a stale file), the UI process connects (`CoreClient`, retry 250 ms to 2 s). `abp::android::coreSocketPath()` is the one place that builds it.

## Debug-only hooks (`-DABP_DEV_TOKEN=ON`)

For tests on a phone that is locked or with nobody to type a password. Never compiled into a normal build.

- `files/dev-seed.json` `{"server","user","token"}`: read once at core start, deleted, the token goes into the real Keystore store under the account `Session` uses, server and user into `core-session.ini`. Push it with `adb shell "run-as org.oriel.client sh -c 'cat > files/dev-seed.json'" < seed.json`.
- `files/dev-cmd.txt`: the core polls it once a second and answers in `logcat -s ORIELDEV`. Commands: `status`, `books <maxMinutes>`, `play <bookId>`, `pause`, `resume`, `seek <sec>`, `rate <x>`, `sleep <min>`, `sleepch`, `cancelsleep`, `next`, `prev`, `stop`, `offline on|off` (every Qt request of the core goes to a dead proxy; Media3's stream is unaffected), `exit`.
- With the phone locked Qt never reaches `main()` in the UI process (the Activity stays stopped), so start the core without a UI: `adb shell am start-foreground-service -n org.oriel.client/org.oriel.PlaybackService` (the shell is allowed to start a foreground service; `PlaybackService.onCreate` boots the core).

Download commands (A5): `dl <bookId>`, `dlebook <itemId>`, `dlpause`, `dlresume`, `dlcancel <id>`, `dlremove <id>`, `dlwifi on|off`, `dlmetered on|off|real` (a fake monitor; `real` restores the platform one and logs what ConnectivityManager says), `dlstatus` (counts, storage, every book with bytes, error and stored chapters). Tips from the A5 device runs: the idle `:core` is frozen by Android a few seconds after nothing in the app is foreground, so start `org.oriel.PlaybackService` right before a command; `adb shell cmd connectivity set-package-networking-enabled false|true org.oriel.client` is a real, reversible network loss for the app (use it instead of airplane mode); `adb shell cmd jobscheduler run -f org.oriel.client 4712` runs the download resume job now; the shell cannot start the non-exported `DownloadService`, so the notification's Pause button is not reachable from adb (`dlpause` runs the same C++ path); with the phone locked Android 17's audio hardening silences `play` from a background start, so offline playback is checked by session, chapters and seek, not by ear.

## Persistent log (diagnostics)

Android's logcat rolls over in minutes, so Oriel keeps its own log: `files/logs/oriel-YYYYMMDD.log` in the app's private storage, one file a day, at most 2 MB each, 7 days kept. Both processes (`ui`, `core`) append to it; each line is `HH:mm:ss.SSS L/Tag [pid:process thread] message`. It records the playback service lifecycle (create, destroy, startForeground, onUpdateNotification and the 10 minute paused-foreground grace), every ExoPlayer event (playback state, playWhenReady and its reason, isPlaying, suppression, audio session and attributes, device info, underruns, AudioTrack init/release, errors with the stack), audio output devices coming and going, the car connection (`OrielCar`), controller commands and media buttons (`OrielSession`), car browse connects, root and children with latency (`OrielLibrary`), commands passed to the Qt core, and Qt `qInfo/qWarning/qCritical` (tag `qt`). While playWhenReady is true a heartbeat is written every 10 s: position, buffered position, state, isPlaying, suppression, underrun count, whether the Qt core thread answered a ping (`core=ok 3ms` or `core=NO REPLY 12000ms`) and the car state. A `STALL` line (position unchanged for 3 beats while isPlaying) is followed by a thread dump. Tokens, passwords, `user:pass@` and url paths are removed (`OrielLog.redact`).

In the app: Settings, About, "Share log" (all days in one text file through the share sheet). From a computer:

    adb shell run-as org.oriel.client ls -l files/logs
    adb shell run-as org.oriel.client cat files/logs/oriel-$(date +%Y%m%d).log > oriel-today.log
    # every day:   for f in $(adb shell run-as org.oriel.client ls files/logs | grep '^oriel-'); do adb shell run-as org.oriel.client cat files/logs/$f; done > oriel-all.log

`run-as` works on debug builds only; a release build needs "Share log". Pure-Java tests (redaction, cap, rotation, stall rule): `packaging/android/test/run.sh` (needs `android.jar` for signatures, found in `$ANDROID_HOME/platforms`).

## Desktop tests

Unchanged: `cmake -S . -B build -G Ninja && ninja -C build && QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir build`, and `bash mockups/tests/run.sh`.

## On-device checks without the app

`tools/android-harness/a2-harness/` (media side) and `tools/android-harness/a2-harness/core/run-tests.sh` (core host, Keystore, the `QtService` workaround regression) are separate throwaway apps; they still work and are kept as regression tests for Qt upgrades.
