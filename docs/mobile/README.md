# Oriel on phones: one-page summary

Written 2026-12-18. Design only; nothing is built yet. Details: [android-design.md](android-design.md), [ios-design.md](ios-design.md). Background research and licensing sources: [../mobile-plan.md](../mobile-plan.md).

## Recommendation

- Android first, then iOS. Same Qt 6 / QML codebase, with a new phone shell in `qml/mobile/`. Qt 6.12 on mobile.
- `PlayerController`, the API client, downloads and the reader are shared unchanged. Each OS adds an audio output, a media session and a token store behind interfaces that already exist (`IAudioOutput`, `IPlatformMediaSession`, `ITokenStore`).
- Android audio is Media3 (ExoPlayer in a `MediaLibraryService`), not Qt Multimedia. Qt has no background playback, media session or audio focus on Android, and Android 17 silences background audio that is not tied to a foreground service.
- iOS audio starts with the existing Qt Multimedia path on AVFoundation, which macOS already uses, with an `AVQueuePlayer` output as the prepared fallback.
- Sync is fixed in shared code before any phone UI: offline listening positions upload, conflicts are decided against a baseline instead of clocks, expired sessions reopen.
- Android v1 in about 40 to 63 focused-agent-days; iOS adds 18 to 31. iOS distribution waits on a licensing decision; a build on the maintainer's own phone does not.

## Architecture

```
                         qml/mobile  (phone and tablet shell)        qml/AppWindow (desktop shell)
                                  \                                   /
                                   +---- qml/components, qml/views --+
                                                  |
                  library   player   session   downloads   reader        (same five objects as today)
                                                  |
   +----------------------------- shared C++ (unchanged) ------------------------------+
   | AbsClient, LibraryCatalog, PlayerController, DownloadManager, ReaderController,   |
   | OfflineBackend, pending store (audio + ebook positions, baseline conflict rule)   |
   +------------+---------------------+---------------------+--------------------------+
                |                     |                     |
          IAudioOutput      IPlatformMediaSession       ITokenStore
                |                     |                     |
 Linux/Win/mac  QtAudioOutput         MPRIS / SMTC / mac    QtKeychain
 Android        Media3AudioOutput     AndroidMediaSession   AndroidTokenStore (Keystore)
                   |  JNI                |  JNI
                   v                     v
                PlaybackService (Java): ExoPlayer playlist, audio focus, foreground
                service, notification, lock screen, Bluetooth
 iOS            QtAudioOutput on      IosMediaSession       AppleTokenStore (Keychain)
                AVFoundation          (shares the macOS
                (fallback: own        MPNowPlayingInfoCenter
                AVQueuePlayer output) code) + AVAudioSession
```

One brain (`PlayerController`) on every platform. Native code makes sound and talks to the OS.

## First three milestones

| # | What | Days | Done when |
|---|---|---|---|
| A0 | Toolchain and spike: Qt 6.12 Android kits, NDK, OpenSSL; the existing app as an APK; a throwaway ExoPlayer service | 3-5 | A server track plays 30 min with the screen off on the maintainer's phone, and six named unknowns are answered (event loop in the background, swipe-away, palette, font scale, APK size, TLS) |
| A1 | Shared groundwork and sync fixes, on master, with desktop tests | 5-8 | Offline audio positions upload; baseline conflict rule, clock-skew estimate and session reopen are tested; desktop unchanged otherwise |
| A2 | Android playback core: service, JNI audio output, media session, Keystore token store, with the desktop compact shell as temporary UI | 8-12 | Hours of screen-off playback, call interruption, Bluetooth and lock-screen controls and the sleep timer work on the phone |

Then A3 phone UI (10-16), A4 downloads (4-7), A5 reader (6-9), A6 release (4-6 plus 14 days of Play closed testing).

## Open decisions for the maintainer

| # | Decision | Recommendation |
|---|---|---|
| 1 | Android audio engine: Media3 service, or keep Qt Multimedia with a thin service around it | Media3. It is the only option that meets Android 17's background-audio rule without hand-rolling the service lifecycle, and it removes the token from stream URLs |
| 2 | Process model for v1: one process (swiping the app away stops playback after a final sync; no Android Auto), or a headless player service from the start | One process for v1. The headless player is 8 to 14 more days and can be added later without changing the UI contract. Revisit if the A0 spike shows the Qt event loop is unreliable in the background |
| 3 | What "v1" contains | Audio, downloads, reader, Read Along and foreground TTS (A0 to A6). No podcasts, no Android Auto or CarPlay, no background TTS. Use the app daily from A2 on |
| 4 | Final app identifier for Android and iOS. It is permanent on both stores, and `org.oriel.client` is marked provisional in the repo | Decide before A6, using a domain or handle the project controls. Use the same id on both stores and on macOS |
| 5 | Android distribution: direct APK only, or also Google Play ($25, 12 testers for 14 days, foreground-service declaration) | Signed APK on the release page first (works with Obtainium), Play closed test in parallel, one signing key for both. Play is also the precondition for Android Auto later |
| 6 | iOS: licensing stance for distribution (options A to G in `ios-design.md` section 9), and the practical preconditions: a current Apple Developer Program membership, an iPhone on iOS 18 or later, full Xcode on the Mac build host | No recommendation on the legal question. Suggested order: personal build first, ask The Qt Company in writing, ship build-from-source instructions, then choose and record the stance before any binary is given to others |

## Decisions recorded 2026-12-18

- Android audio engine: **Media3 service** (as recommended).
- v1 process model: **headless player service** from the start. This overrides the one-process recommendation: playback survives swipe-away and Android Auto becomes possible. Adds roughly 8 to 14 days to the plan; milestone A2 and the Android Auto deferral need revisiting.
- Distribution: **signed APK on the release page plus a Play closed test**, one signing key for both.
- Still open: v1 scope, final app identifier, iOS licensing stance.
