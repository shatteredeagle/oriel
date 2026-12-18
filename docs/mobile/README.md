# Oriel on phones: one-page summary

Written 2026-12-18. A0 spike run the same day: results in [a0-results.md](a0-results.md), setup in [a0-setup.md](a0-setup.md); the design below is not yet updated for them. Details: [android-design.md](android-design.md), [ios-design.md](ios-design.md). Background research and licensing sources: [../mobile-plan.md](../mobile-plan.md).

## Recommendation

- Android first, then iOS. Same Qt 6 / QML codebase, with a new phone shell in `qml/mobile/`. Qt 6.12 on mobile.
- `PlayerController`, the API client, downloads and the reader are shared unchanged. Each OS adds an audio output, a media session and a token store behind interfaces that already exist (`IAudioOutput`, `IPlatformMediaSession`, `ITokenStore`).
- Android audio is Media3 (ExoPlayer in a `MediaLibraryService`), not Qt Multimedia. Qt has no background playback, media session or audio focus on Android, and Android 17 silences background audio that is not tied to a foreground service.
- The service is headless from the start: it owns playback, the chapter queue, sync timers and the Audiobookshelf session, so playback survives swiping the app away and works with no Activity. Recommended: run the existing C++ core headless inside the service and make the Qt UI a client, instead of porting the API client and offline queue to Java (`android-design.md` section 15). A0 gates this; a Java port is the fallback, about 7 to 10 days dearer.
- Android Auto is required in v1: a four-tab browse tree (Continue Listening, Recently Added, Library, Downloads) served from a disk snapshot so it works cold and offline, voice "play X", custom actions for speed, sleep timer, bookmark and 30 second skips. Audiobooks only; no reader or TTS in the car. It adds an extra manual Play review that holds all app updates until passed (`android-design.md` section 16). Android Automotive OS is a non-goal.
- iOS audio starts with the existing Qt Multimedia path on AVFoundation, which macOS already uses, with an `AVQueuePlayer` output as the prepared fallback.
- Sync is fixed in shared code before any phone UI: offline listening positions upload, conflicts are decided against a baseline instead of clocks, expired sessions reopen.
- Android v1 in about 62 to 97 focused-agent-days (was 40 to 63 before the headless and Android Auto decisions); iOS adds 18 to 31. Daily-usable on the phone after A2 (28 to 43 days), usable in the car after A3 (35 to 54). iOS distribution waits on a licensing decision; a build on the maintainer's own phone does not.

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
                PlaybackService (Java, headless, own process): ExoPlayer, audio focus,
                foreground service, notification, lock screen, Bluetooth, Android Auto
                browse tree; hosts the C++ core (player, sync, catalog) with no UI
 iOS            QtAudioOutput on      IosMediaSession       AppleTokenStore (Keychain)
                AVFoundation          (shares the macOS
                (fallback: own        MPNowPlayingInfoCenter
                AVQueuePlayer output) code) + AVAudioSession
```

One brain (`PlayerController`) on every platform. Native code makes sound and talks to the OS. On Android the brain runs inside the headless service and the Qt UI is a client of it; on desktop and iOS it stays in the app process.

## First three milestones

| # | What | Days | Done when |
|---|---|---|---|
| A0 | Toolchain and spike: Qt 6.12 Android kits, NDK, OpenSSL; the existing app as an APK; a throwaway Media3 service plus a Qt core booted inside a service | 4-6 | A server track plays 30 min with the screen off, and eight named unknowns are answered (swipe-away, headless Qt in a service and its cold start, IPC choice, palette, font scale, APK size, TLS). Picks core option Q (Qt core in the service) or K (Java port) |
| A1 | Shared groundwork, sync fixes and a headless-capable core, on master, with desktop tests | 8-13 | Offline audio positions upload; baseline conflict rule, clock-skew estimate and session reopen are tested; `AppContext` split into a UI-free core plus UI glue; browse snapshot writer tested |
| A2 | Headless playback service (daily-usable on the phone): service-hosted core, JNI audio output, media session, Keystore token store, UI as an IPC client with the desktop compact shell | 16-24 | Swipe-away keeps playing; hours of screen-off playback, call interruption, Bluetooth and lock-screen controls, sleep timer, reboot-and-resume |

Then A3 Android Auto (7-11, usable in the car), A4 phone UI (11-17), A5 downloads (5-8), A6 reader (6-10), A7 release (5-8 plus 14 days of Play closed testing and the car review).

## Open decisions for the maintainer

| # | Decision | Recommendation |
|---|---|---|
| 1 | Headless core: Qt core in the service (Q) or a Java port (K) | Q, decided by the A0 spike. You need to do nothing now; if A0 fails the Qt-in-a-service questions it comes back to you with K costed (about 7 to 10 days more, then two implementations of the sync rules) |
| 2 | Android Auto for people who install the APK: it needs Android Auto's developer mode and "unknown sources" in the phone, and a Play build for everyone else. Updates to the Play listing are held until the car review passes | Accept it. Document the developer-mode step for APK users, prototype on the internal test track only, and run the DHU checklist (`android-design.md` section 16.9) before the first Play upload |
| 3 | Final app identifier for Android and iOS. It is permanent on both stores, and `org.oriel.client` is marked provisional in the repo | Decide before A7, using a domain or handle the project controls. Use the same id on both stores and on macOS |
| 4 | iOS: licensing stance for distribution (options A to G in `ios-design.md` section 9), and the practical preconditions: a current Apple Developer Program membership, an iPhone on iOS 18 or later, full Xcode on the Mac build host | No recommendation on the legal question. Suggested order: personal build first, ask The Qt Company in writing, ship build-from-source instructions, then choose and record the stance before any binary is given to others |
| 5 | Confirm v1 scope: audio, Android Auto, downloads, reader, Read Along and foreground TTS (A0 to A7). Not in v1: podcasts, CarPlay, background TTS, Android Automotive OS | Yes. Use the app on the phone daily from A2 and in the car from A3 |

## Decisions recorded 2026-12-18

- Android audio engine: **Media3 service** (as recommended).
- Process model: **headless player service from the start**. Playback survives swipe-away and the service starts with no Activity. Folded into the design and the plan above; the effort estimate went from 40 to 63 to 62 to 97 days with Android Auto.
- Android Auto: **required in v1** (previously deferred). Media3 `MediaLibraryService`, audiobook only, offline-first.
- Distribution: **signed APK on the release page plus a Play closed test**, one signing key for both.
- Still open: final app identifier, iOS licensing stance, and the v1 scope confirmation above.
