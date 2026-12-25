# A2 results: headless playback service, integrated

Run 2026-12-18 on a Linux desktop. The three pieces built separately (Media3 service, core host, core IPC) were built together as the real `oriel` APK (`org.oriel.client`, debug, arm64 on a Samsung S26 Ultra / Android 17, x86_64 on the `oriel_a0` emulator / Android 14) and exercised against the live Audiobookshelf 2.39.0 server with one book (Bossypants, 5.5 h, 39 chapters, one file; the server had no progress for it before, and the record was deleted again afterwards, so the library is as found). Build commands: `docs/build-android.md`.

"Observed" means seen in a log, a `dumpsys` or a screenshot in this run. Everything else says so.

## What runs

- **UI process** (`QtActivity`, main process): the unchanged desktop QML shell in its compact layout, fed by `RemoteAppContext` / `CoreClient`. It never owns a core. At start `UiLauncher` (Java) starts and binds `CoreService` (the bind keeps the core's process priority up while the UI is on screen) and asks for `POST_NOTIFICATIONS` once.
- **Core process** (`:core`): `PlaybackService` (Media3) and `CoreService` (Qt, `-service`). `runServiceMain` builds the `OrielCore` with `Media3AudioOutput`, `AndroidMediaSession` and the Keystore token store, restores the session once, and hosts `CoreServer` on `<filesDir>/core.sock`. `CoreServer`'s visibility vote (any UI client visible) drives `setUiClientVisible`. After a core restart the last book is parked (not played) once the session is back, so the notification and a media button have something to act on.
- **Start paths:** the UI (`UiLauncher`), and `PlaybackService.onCreate` (a media button, Android Auto, the shell) which calls `CoreHost.ensureStarted`. Core ready 109 to 129 ms after the process exists on the phone, 381 ms on the emulator.
- **Socket decision:** an absolute path in `getFilesDir()` (details in `build-android.md`). Works across the two processes on both devices.

## Checklist (design section 12 items 1 to 11 and 14, A2 exit line)

Legend: PASS observed on a device; PARTIAL what was observed is in the note; USER needs the maintainer's hands or ears.

| # | Item | Result | Evidence and notes |
|---|---|---|---|
| 1 | Sign in over LAN http | PARTIAL | A seeded token (debug hook) signed in against the live server on phone and emulator: 185 books across two libraries, library and covers shown in the UI (emulator screenshot; the covers tear diagonally on the emulator's software GPU, A0 finding 4). The typed login form shows on a fresh install (emulator screenshot behind the permission dialog); typing a real password was not possible (not available to the agent). https and private CA: not tried (USER) |
| 2 | Play 3 h screen off; battery. Offline book in aeroplane mode | PARTIAL | Playback with the screen off and no UI: PASS for the minutes tested (phone `Dozing`, locked, 80 s plus the offline run), core stayed alive and synced. 3 hours and battery use: USER. Downloaded book offline: not part of A2 (downloads are A5) |
| 3 | Bluetooth headset | USER | Not tried; `cmd media_session dispatch` covers the same entry points (see 7) |
| 4 | Car Bluetooth | USER | A3 |
| 5 | Wired headphones unplugged | USER | Not tried (S1 noted the same) |
| 6 | Call, alarm, navigation prompt | USER | Audio focus handling was observed with a second client in S1's harness only |
| 7 | Lock screen and notification: all buttons | PARTIAL | Notification present (channel `oriel_playback`, category transport, 3 actions, FOREGROUND_SERVICE while playing; stays when paused). `cmd media_session dispatch` play, pause, play-pause, next, previous, fast-forward, rewind all arrived in the C++ player and the new state came back (`status` lines: pause then play, next went to chapter 2, fast-forward +30 s, rewind -30 s). Tapping the real buttons, scrubbing and cover art on the lock screen: USER |
| 8 | Speed 1.5x and 2.5x | PARTIAL | 1.5x set over the core: position advanced at the right rate and the rate shows in the status; pitch and artefacts by ear: USER; 2.5x not tried |
| 9 | Sleep timer, end-of-chapter variant | PARTIAL | `sleep 1` (minutes) paused after 60 s on the phone with the screen off; sleep to end of chapter: not run. The fade by ear: USER |
| 10 | Paused overnight, play from the lock screen | USER (part PASS) | Not overnight. Related: with the core killed (`kill -9`) and the UI gone, `cmd media_session dispatch play` restarted the playback service, the core parked the last book and playback started at the right place (phone) |
| 11 | Wi-Fi to mobile data mid-stream | USER | Not tried |
| 14 | Swipe away while playing, reopen | PASS (emulator) / PARTIAL (phone) | Emulator: UI task removed (`am kill` after Home) and also `kill -9` of the UI pid while playing: `:core` stayed, audio and notification stayed, the server position kept advancing (3265.5 to 3295.6 over 25 s with no UI), reopening showed the mini player with the live position (55:08, playing) a few seconds after the start. Phone: the UI process was not started with the screen locked (Qt does not reach `main()` while the Activity is stopped behind the keyguard) and the maintainer was using the phone, so the phone swipe-away is USER. The phone core survived `adb install` replacing the app and playing with no UI process at all (the usual state in these runs) |
| A2 | Kill the UI process mid-book, reopen | PASS (emulator) | see 14, `kill -9` variant. The UI reconnects (client count 1 again, `ui visible: 1` in the core log) |
| A2 | Reboot and resume from the lock screen | USER | Not done (the agent must not reboot the phone). The state it needs exists: `lastplayed.json`, parked book after start, media button restart |
| g | Offline, then reconnect uploads | PASS (core level) | The phone's package network deny (`cmd connectivity set-package-networking-enabled`) did not stop the app's traffic on this device, so airplane mode was not used (it would have dropped the wireless adb link that the agent needs to restore it). Instead a debug command sent every Qt request of the core to a dead proxy while ExoPlayer kept streaming from its buffer: playing 50 s offline advanced the local position to 3235.7 while the server stayed at 3170.2; the pending entry was `dirty:true`; after the proxy was removed the 60 s timer uploaded it (server 3235.7). Also: a dirty entry survived the core being replaced by an `adb install` and was uploaded after the restart. A real network drop: USER (checklist 11/12 area) |
| h | Memory and cold start | PASS (numbers) | See below |

## Numbers

| Measure | Value | Where |
|---|---|---|
| Core ready after process start | 109 to 129 ms (`core READY`) | phone, debug |
| Core ready, cold, with UI | 381 ms | emulator |
| UI cold start `am start -W` TotalTime | 821 to 1013 ms (first run after install 1828 ms) | emulator x86_64 debug, software GPU |
| `:core` PSS while streaming | 104 MB (RSS 213 MB) | phone, arm64 debug |
| `:core` PSS paused, signed in | 71 MB (RSS 192 MB) | emulator |
| UI process PSS with library and mini player | 150 MB (RSS 281 MB) | emulator |
| UI cold start and UI PSS on the phone | not measured (screen locked or in use) | USER / next run |
| APK | 105 MB debug (A0: 91.5 MB release, unoptimised) | |

## Bugs found and fixed in this run

1. `AndroidManifest.xml`: a `--` inside an XML comment (`-- %%...%% --`) broke Qt's manifest step (`Expected '>'`). Comment reworded.
2. `PlaybackService` never started the core. `CoreHost.ensureStarted` was only called by the (not yet existing) browse callbacks, so a media button or `am start-foreground-service` of the playback service alone gave a session with no core. `onCreate` now calls it.
3. The UI "Listen" loaded and parked the book (the service core never autoplays). `CoreServer` now plays a book loaded by a UI `player.loadBook` once it has loaded (an explicit user action); the core's own restart paths still park.
4. After a core restart there was no book for the session or a media button to act on. The core parks the last played book once the session is back (never plays).
5. A background `startForegroundService` from the core is refused by the system (`ForegroundServiceStartNotAllowedException`, observed when a debug command asked a core with no UI to play). Real flows are exempt (UI visible, media button); the debug flow starts the service from the shell first. Not a product bug, but it fixes the rule for A3: a play request that arrives over the car's browse session is exempt too, a play started by the core itself on a timer would not be.

## Foreground promotion, the S2 open issue

The core must not be frozen while it plays. Observed: with the UI process gone, `:core` stayed at the foreground-service process state while playing (playback advanced and synced for minutes with the phone `Dozing`), and was still not frozen 4 minutes after pausing (the media notification keeps it at perceptible priority). What was added: the UI binds `CoreService` with `BIND_IMPORTANT` while it is alive, and `PlaybackService` promotes itself on every start path (S1). What is still open: after Media3 leaves the foreground following a long pause, Android may freeze `:core` (S2 measured 7 s after the last caller in a harness with nothing foreground), and then the 60 s retry for a pending upload does not run until something wakes the process (a media button, the UI, a boot). Positions are written to disk first, so nothing is lost, only delayed. If this matters, A3 can use a `WorkManager` job (network constraint) that only calls `CoreHost.ensureStarted`.

## Effort

Plan: A2 is 16 to 24 days for the whole milestone; the integration part (this run) is not broken out in the plan. Actual: about 3 hours of wall clock for the integration, one build-fix cycle per change (arm64 debug rebuild 1 to 2 minutes under load 24). The time went into the locked-phone test setup (hooks, no UI), not into the wiring, which worked at first launch once the manifest comment was fixed.

## Open issues

- Qt's `main()` does not run in the UI process while the Activity is stopped (phone locked): a UI test on the phone needs an unlocked screen. Core-side checks work without it.
- The shell's first screen focuses the search box and opens the keyboard on start (UX, A4).
- Hardware back on the library page finishes the Activity (A4 navigation).
- Notification "next/previous" follow chapters; the design default for headsets is skip by seconds (A3/A4 setting).
- `abp_audio` still links Qt Multimedia on Android (APK size, A1/A2 follow-up from A0).
- The phone's per-package network deny did not block the app; a real offline test needs airplane mode with a non-wireless adb link (USB) or a person.
- Debug hooks (`ABP_DEV_TOKEN`) exist in `core_host.cpp`; they are compiled out of normal builds, and the release CI must keep `ABP_DEV_TOKEN` off.
- Cleartext http is allowed globally by the network security config (A0/S1 note); per-host setting with the sign-in work.

## Recommendation for A3 (Android Auto)

Go. The process split, the IPC and the Media3 session work together on both devices; A3 can start from `PlaybackService`/`LibraryCallback`. Before it: (1) the maintainer runs the USER items above once on the phone (swipe-away from One UI recents, real notification buttons, lock-screen resume, a Bluetooth headset), 15 minutes; (2) decide the pending-upload-while-frozen policy (WorkManager nudge or accept); (3) implement `onPlaybackResumption` from `CoreHost.lastPlayed` (the core already parks the last book, but a cold car start needs the answer before Qt is up).
