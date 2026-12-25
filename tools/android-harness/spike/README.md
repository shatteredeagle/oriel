# A0 spike (throwaway)

Throwaway code for milestone A0 (docs/mobile/a0-results.md). Not part of the Oriel build, not shipped, not
production quality. One Qt project that builds an APK with:

- `SpikePlaybackService` (Java, Media3 `MediaLibraryService` + ExoPlayer), default process.
- A headless Qt service (`org.qtproject.qt.android.bindings.QtService`, process `:core`, argument `-service`)
  that runs a `QCoreApplication` with a heartbeat timer, a `QNetworkAccessManager` poll of the server, and a
  `QLocalServer` for the IPC question.
- A minimal QML Activity that logs the palette and font scale and pings the core over `QLocalSocket`.

Build and run commands: docs/mobile/a0-setup.md (there is no run script; `swipe-test.sh` in this folder drives the swipe-away check). Log tag: `ORIELSPIKE`.
