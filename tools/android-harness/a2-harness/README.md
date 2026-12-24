# A2 harness (throwaway, S1)

A headless Qt service (`org.oriel.a2harness`) that wires `PlayerController` + `Media3AudioOutput` +
`MediaSessionBridge` + `AndroidMediaSession` against a fake backend, plus `TestReceiver` (audio-focus
holder and a `MediaController` client). It compiles the real Java from `packaging/android/src` (the repository root comes from `ORIEL_SRC_DIR`, default `../../..`; see `packaging/build.gradle`). Not shipped; delete once the real app target
runs the same checks.

Build: `qt-cmake -S tools/android-harness/a2-harness -B <dir> -G Ninja -DQT_HOST_PATH=... ` then `ninja apk` (env: docs/mobile/a0-setup.md).
Run: grant POST_NOTIFICATIONS, `am start-foreground-service -n org.oriel.a2harness/org.oriel.harness.HarnessQtService`,
then append commands to `files/cmd` with `run-as` (see the header of `main.cpp`). Serve two ~60 s mp3 files over http
(`adb reverse` makes them reachable); the url may carry `?token=...` to check it ends up in a header.
Log tag `ORIELA2`.
