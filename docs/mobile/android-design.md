# Oriel for Android: design

Status: design only, written 2026-12-18. No app code was written or built for it. It builds on `docs/mobile-plan.md` (research, licensing, market) and replaces that plan's engine recommendation and phase list. Effort is in focused-agent-days (one agent, one full day, not waiting on hardware), judged, not measured. Not legal advice.

## Summary

1. Ship Android first, as the same Qt 6 / QML app with a new phone shell in `qml/mobile/` and a small Java layer. No second codebase.
2. Audio on Android goes through Media3 (ExoPlayer inside a `MediaLibraryService`), wired in as a second `IAudioOutput`. Qt Multimedia is not used for playback on Android. Reason: Qt has no background-playback, media-session or audio-focus API (QTBUG-134659 is open and says so), and Android 17 silences background audio that is not tied to a foreground service.
3. `PlayerController` stays the only brain: position model, chapters, sync cadence, sleep timer and bookmarks are the desktop code, unchanged. Java makes sound and talks to the OS, nothing else.
4. One process in v1. Swiping the app away stops playback after a final sync. Android Auto is not in v1, because it needs the player to start without the activity.
5. Sync gets fixed in shared code before any phone UI: offline listening positions are uploaded, conflicts are decided against a baseline instead of clocks, expired sessions reopen. Desktop gets the same fixes.
6. Phone UI: bottom tabs (Home, Library, Downloads, Settings), a mini player, a full-screen Now Playing sheet, a title page with Listen / Read / Read Along, and the existing reader page inside new touch chrome.
7. Token storage: a small Android Keystore store behind the existing `ITokenStore`. QtKeychain is not cross-built.
8. Distribution: signed APK from releases first (Obtainium, own F-Droid-style repo), Play closed test in parallel. Qt stays dynamically linked, as on desktop.
9. Requires Qt 6.12 on mobile (the repo's CMake floor is 6.5; dev builds use 6.12.1). Android 9 (API 28) to Android 17 (API 37), arm64 for release, x86_64 for the emulator.
10. About 40 to 63 days to a public v1 (milestones A0 to A6). The first usable build on the maintainer's phone comes after A2 (16 to 25 days).

## Milestones

| # | Milestone | Days | Exit criterion |
|---|---|---|---|
| A0 | Toolchain and spike | 3-5 | Existing app runs on the phone; an ExoPlayer service plays one server track for 30 min with the screen off; the six spike questions (section 14) are answered |
| A1 | Shared groundwork and sync fixes | 5-8 | Desktop builds and tests unchanged; offline audio positions upload; conflict and session-reopen tests pass on desktop |
| A2 | Playback core on Android | 8-12 | Hours of screen-off playback, call interruption, Bluetooth buttons, lock-screen controls, sleep timer; UI is still the desktop compact shell |
| A3 | Phone UI | 10-16 | All phone screens with real data; mock renders at three sizes in light and dark; TalkBack pass |
| A4 | Downloads and offline | 4-7 | Download with the screen off, aeroplane-mode playback, positions reach the server afterwards |
| A5 | Reader on phones | 6-9 | Read, Read Along and Listen (TTS) usable one-handed on a 6 inch phone |
| A6 | Release | 4-6 (+14 calendar days for the Play closed test) | Signed APK on the release page, AAB in Play closed testing, notices and build docs complete |
| later | Android Auto, background TTS, widgets, SD card, two-page tablets | 12-20 | separate decision |

Total A0 to A6: 40 to 63 days. `docs/mobile-plan.md` estimated 29 to 50 for Android; the difference is the sync work (A1), the title page and the reader chrome, which that plan did not count.

## 1. Product scope

### v1 (A0 to A6)

- Sign in to one server (address, user, password), token in the Android Keystore.
- One entry per title, as on desktop (`LibraryCatalog`, `mergeEditions`): Listen, Read, Read Along on one title page.
- Streaming and downloaded playback in the background, with lock-screen, notification, headset and car Bluetooth controls.
- Chapters, speed (pitch kept), skip, sleep timer (minutes or end of chapter, with fade), server bookmarks.
- Progress sync that is correct across devices and across offline periods.
- Downloads of audio and EPUB to app-private storage, Wi-Fi only by default.
- EPUB reader with CFI progress sync, Read Along (BookBridge word map, gap hold), reader bookmarks and highlights, search.
- Listen (TTS) while the reader is on screen.
- TalkBack support, system dark mode, font scale.
- Phones and tablets (tablets get a navigation rail and wider layouts, not a different app).

### Later, in rough order

- Android Auto browse and play (needs the headless player, section 5.6, and Play distribution).
- Listen (TTS) in the background with its own media session.
- Home-screen widget, quick-settings tile, notification bookmark action.
- Downloads to an SD card; user-initiated data transfer jobs instead of a foreground service.
- Two-page reader spread on tablets, page-turn animation, volume-key page turns.
- Automatic rewind after long pauses, shake to extend the sleep timer.
- Multiple servers or accounts.

### Not planned

Podcasts (not in `SPEC.md`), Chromecast (needs Google Play Services, which would close the F-Droid route), Wear OS, PDF.

## 2. What is shared and what is new

Sizes are from the repo today (`wc -l`).

### Shared unchanged (C++)

`src/api/**` (client, models, catalog, merge, cover cache, ebook pending store), `src/downloads/**`, `src/reader/**` (EPUB, paginator, CFI, word map, alignment, gap hold, search, annotations, `TtsReader`), `src/app/app_context.*`, `offline_backend.*`, `downloads_controller.*`, and `src/audio/playercontroller.*`. That is roughly 9,000 of the 9,600 lines of C++. `AppOptions` already takes an injected `IAudioOutput` and `ITokenStore`, so Android plugs in without touching `AppContext`.

### Changed in shared code (A1)

| File | Change |
|---|---|
| `src/api/abs_client.*` | Reopen an expired session (404 on sync), surface 401 to the UI, expose the HTTP `Date` header for a clock-skew estimate, add the audio progress PATCH used by the offline queue |
| `src/api/ebook_pending.*` | Becomes the general pending store, or gains a sibling `audio_pending.*` (section 8) |
| `src/app/offline_backend.*` | Offline sessions write to the pending store instead of `QSettings` `offline/position/` and are uploaded later |
| `src/audio/platform/mediasession.h` | `MediaMetadata` gains `chapterStartSec`, `chapterEndSec` and `bookTitle` (fields may be added per `types.h` rules); new signal pair for interruptions is not needed (section 5.3) |
| `src/audio/playercontroller.*` | `syncIntervalMs` adjustable at run time; per-book rate (fixes the known gap where `openBook` reapplies the default speed) |
| `src/audio/CMakeLists.txt` | `if(UNIX AND NOT APPLE AND NOT ANDROID AND TARGET Qt6::DBus)`; `qtaudiooutput.*` and `Qt6::Multimedia` only when `NOT ANDROID`; new `ANDROID` branch |
| `src/api/CMakeLists.txt` | `find_package(Qt6Keychain)` only when `NOT ANDROID` |
| `src/app/main.cpp` | Mobile branch: style `Basic`, no portable mode, no dev screenshot driver, picks the mobile shell |
| `CMakeLists.txt` | QML file lists split into shared, desktop and mobile; `if(ANDROID)` packaging block; `ABP_BUILD_TESTS` default off on Android |

### New for Android

| Piece | Where | Size guess |
|---|---|---|
| `Media3AudioOutput` (`IAudioOutput` over JNI) | `src/audio/platform/android/media3output.{h,cpp}` | 350 lines C++ |
| `AndroidMediaSession` (`IPlatformMediaSession` over JNI) | `src/audio/platform/android/mediasession_android.{h,cpp}` | 250 lines C++ |
| `AndroidTokenStore` (`ITokenStore`) | `src/api/platform/android/token_store_android.cpp` | 120 lines C++ |
| `PlatformServices` (keep screen on, metered network, safe areas, share, open settings) | `src/app/platform_services.{h,cpp}` plus per-OS files | 250 lines C++ |
| `PlaybackService`, `BookPlayer`, `PlayerBridge`, `TokenVault`, `DownloadService`, `OrielActivity` | `packaging/android/src/org/.../*.java` | 1,200 to 1,800 lines Java |
| Manifest, Gradle file, resources, icons | `packaging/android/` | small |
| Phone shell | `qml/mobile/**` | 3,000 to 4,000 lines QML |

Java, not Kotlin: Media3 is a Java API, Qt's Gradle template compiles Java out of the box, and the layer is small. Kotlin would add a toolchain and a runtime for no gain here.

### QML: reuse, adapt, replace

| Desktop file | Verdict | Notes |
|---|---|---|
| `components/Theme.qml` | Adapt | Add touch tokens (`touchMin` 48, `gutter` 16, `sheetRadius`), and explicit light and dark token sets used when the platform palette is not trustworthy (spike question 3). Rules in `docs/design.md` stay: no gradients, shadows, icon fonts |
| `components/Glyph.qml`, `CoverImage.qml`, `ThinProgress.qml`, `Fmt.js`, `FilteredModel.qml`, `Prefs.qml`, `EmptyState.qml`, `SearchField.qml` | Reuse | `Prefs.rates` gains finer steps on mobile |
| `components/GlyphButton.qml`, `Scrubber.qml`, `TransportControls.qml` | Adapt | Minimum 48 x 48 hit area, no hover or tooltip dependence, `Accessible` actions; `Scrubber` needs a thumb that can be dragged with a finger and a time bubble |
| `views/LoginView.qml` | Adapt | Already one column under 520 px. Add keyboard insets, `inputMethodHints` for the address field, plain-http warning |
| `views/SettingsView.qml` | Adapt | Already one column under 560 px. Drop Keyboard Shortcuts, add the mobile sections (section 4.7) |
| `views/DownloadsView.qml` | Adapt | Rows are fine. Trash button becomes swipe or long-press, plus a storage bar |
| `views/NowPlayingView.qml` | Split | Its compact branch (under 820 px, Chapters / Bookmarks switch) is the starting point for the phone sheet, but transport lives in `TransportBar` on desktop. Extract `chapterList` and `bookmarkList` into components; build `mobile/NowPlayingSheet.qml` from them |
| `views/ReaderView.qml` (857 lines) | Split | Extract the page stage (image, `TapHandler`, `DragHandler`, selection painting, gap note) into `components/ReaderStage.qml`. Desktop keeps its toolbar and popups; mobile wraps the stage in `mobile/ReaderPage.qml` with auto-hiding chrome and bottom sheets |
| `views/ReaderListen.qml` | Adapt | Popup becomes a bottom sheet |
| `views/GroupView.qml` | Replace | Table with header row; phone gets `mobile/GroupList.qml` (cover strip, name, count) |
| `views/LibraryView.qml` (519 lines) | Replace | Sortable table, hover, right click. Phone gets `mobile/LibraryPage.qml` (grid and list of cards) on the same model roles |
| `AppWindow.qml`, `components/Sidebar.qml`, `SidebarRow.qml`, `TransportBar.qml`, `TransportInfo.qml`, `TransportExtras.qml`, `VolumePopup.qml`, `ChapterPopup.qml`, `BookMenu.qml` | Replace | `mobile/MobileWindow.qml`, `TabBar`/`NavRail`, `MiniPlayer`, `NowPlayingSheet`, `ChapterSheet`, `BookSheet` (same entries as `BookMenu`, as a bottom sheet) |
| `qml/mock/**` | Reuse | `MockMain.qml` gets a switch for the mobile shell; this is how phone UI is built and rendered on a Linux machine without a phone |

`qml/Main.qml` picks the shell: `MobileWindow` when `Qt.platform.os` is `android` or `ios`, or when `ORIEL_UI=mobile` is set (so the phone UI runs in a desktop window during development). `MobileWindow` has the same five properties as `AppWindow` (`library`, `player`, `session`, `downloads`, `reader`), so the data seam in `docs/design.md` holds.

There is no in-app volume on mobile. The hardware keys control the media stream; `player.volume` stays at 1 and is only used for the sleep-timer fade.

## 3. Navigation

Phone (width under 600 dp):

```
+----------------------------------+
| page title            search sort|   top bar, 56 dp
|                                  |
|            content               |
|                                  |
+----------------------------------+
| cover  Title - Chapter    ||  +30|   MiniPlayer, 64 dp, only with a book loaded
+----------------------------------+
|  Home   Library  Downloads  More |   tab bar, 64 dp + bottom inset
+----------------------------------+
```

- Four tabs. Home is "continue" (in-progress titles, audio and ebook, most recent first), then recently added. Library holds Books, Series and Authors as a segmented switch under the top bar. Downloads. Settings.
- Each tab owns a `StackView`. A title opens the title page on that stack. System back pops the stack, then closes sheets, then leaves the app from a tab root.
- Tapping the active tab again scrolls to the top; on Library a second tap focuses search. This keeps search reachable with one hand.
- MiniPlayer: cover, title, chapter, play/pause, skip forward. Tap or swipe up opens Now Playing as a full-screen sheet; swipe down or back closes it.
- The reader is full screen and hides tabs and MiniPlayer.
- Library switcher ("All libraries" and each library) sits in the Library top bar title as a dropdown, shown only with two or more libraries, as on desktop.

Tablet (600 dp and wider): the tab bar becomes a navigation rail on the left edge, MiniPlayer spans the bottom, the grid gets more columns, the title page and Now Playing use two columns (cover and actions left, chapters right) from 840 dp. Same QML files, switched on a `Theme.sizeClass` of `compact`, `medium`, `expanded`. The desktop shell is not used on tablets: it assumes hover, right click and a keyboard.

Hardware keyboards (tablets, Chromebooks): Space, arrows, `[` and `]` keep working through a small set of `Shortcut`s in `MobileWindow`; the full desktop list is not carried over.

## 4. Screens

### 4.1 Sign in (`LoginView`, adapted)

Address, user, password, Sign In. The address field uses URL input hints and no auto-capitalisation. If the address starts with `http://` a line under the field says the connection is not encrypted and anyone on the network can read the password; signing in is still allowed, because many servers are LAN-only. The four existing login errors stay. On first successful sign-in the token goes to the Keystore store and the password is dropped.

### 4.2 Home

Sections: Continue (up to 10 titles, large covers, progress line, "Listened 40% · Read 12%"), Downloaded (if any), Recently added. A tap on a Continue item with audio starts playback at once and opens nothing; a tap on the text area opens the title page. Pull down refreshes the catalog (`LibraryCatalog.refresh()`).

### 4.3 Library

- Grid (default, 3 columns on phones, cover plus two text lines) or list (cover 56 dp, title, author, status line, format glyphs). Toggle in the top bar.
- Sort opens a bottom sheet with the six desktop sort keys and direction. Search is the existing word search, including `format:ebook` and `format:audio`.
- Filter chips under the top bar: All, In progress, Not started, Finished, Downloaded.
- Long press opens `BookSheet`: Listen, Read, Read Along, Download or Remove, Download Ebook, Show Author, Show Series. Entries the backend cannot do are left out, as on desktop.
- Series and Authors are lists; a row opens the filtered library, series in volume order.

### 4.4 Title page (`mobile/BookPage.qml`, new)

Desktop has no title page (context menu plus Now Playing). Phones need one, because there is no right click and a tap must not always start audio.

- Cover, title, author (tappable), narrator, series (tappable), duration, format glyphs.
- Primary button, full width, thumb height: "Continue · 5:12:03 left" or "Listen". Under it, as equal secondary buttons where they apply: "Read" (shows "12%" when started) and "Read Along" (only when `reader.available` for this book, as today).
- Download row: "Audio · 412 MB" and "Ebook · 1.2 MB" each with a state (Download, 42%, Downloaded, Remove).
- Status line: "Listened 40% · Read 12%", finished flag, and the conflict notice from section 8 when there is one.
- Chapters (collapsed to the current one plus two neighbours, expandable), description, bookmarks count.
- Data: `LibraryModel` roles for the header, `AbsClient::fetchItemDetail` for chapters and description, `DownloadsController.stateOf` for download state.

### 4.5 Now Playing (`mobile/NowPlayingSheet.qml`)

Top to bottom: collapse handle, cover (shrinks on short screens), title and chapter title, chapter scrubber with elapsed and remaining for the chapter, a thin whole-book progress line with "5:12:03 of 12:40:11", transport row, then a row of four: speed, sleep, bookmark, chapters.

- Transport row, all in the lower third: previous chapter, skip back (shows the configured seconds), play/pause (72 dp), skip forward, next chapter.
- The scrubber covers the current chapter, not the book. A 12 hour book on a 300 dp slider is unusable; chapter length is the right scale. The book line below it is display only. Seeking across the book is done through the chapter list.
- Speed sheet: presets (0.75 to 2.0 from `Prefs.rates`, plus 2.5 and 3.0) and a slider in 0.05 steps. The speed is remembered per book, with the default from Settings for new books.
- Sleep sheet: 15, 30, 45, 60 minutes, end of chapter, custom, and Cancel when active. Remaining time shows on the button. Uses `startSleep`, `startSleepEndOfChapter`, `cancelSleep` and the existing fade.
- Bookmark: one tap adds a server bookmark at the position (`addBookmark()`), with a snackbar offering Rename. The list is the second tab of the chapters sheet.
- Read Along button appears here when the word map is ready, as on desktop.
- Gestures: swipe down closes; double tap on the left or right half of the cover skips back or forward. No other hidden gestures.

### 4.6 Downloads

Summary line and storage bar (used by Oriel, free on device), one row per download with state, swipe left to remove (with undo), Retry on failures, Remove All with confirmation. A banner explains when downloads are waiting for Wi-Fi.

### 4.7 Settings

Account; Playback (default speed, skip back, skip forward, default sleep timer, "Next and previous buttons on headsets and cars": Skip (default) or Chapter, "Pause when headphones are unplugged": on); Downloads (Wi-Fi only: on, storage used, cache limit, Clear Cache); Reader (font, theme, highlight, keep screen on); Ebook sync server (BookBridge); Battery (a short page explaining how to exempt Oriel on phones that kill background apps, with a button to the system app-info page); About (version, licences from `qrc:/legal/THIRD-PARTY-NOTICES.md`, source link, "independent client" line per `docs/brand.md`).

### 4.8 Touch and one-handed rules

- Every target at least 48 x 48 dp, 8 dp apart.
- Primary actions in the lower half; nothing essential only in the top bar except search and sort, which have the tab double-tap route.
- Sheets come from the bottom and close by swipe down or back.
- Long press always equals "more actions" and always has a visible alternative (a "more" glyph on the row in list view).
- No hover states. `Theme.hover` is used for pressed feedback only.
- Edge-to-edge: Android 15 and later draw behind the system bars for apps that target API 35 or higher. All bars pad by the safe-area insets (Qt 6.9 added a `SafeArea` attached type; confidence medium, confirm in A0), otherwise through `PlatformServices`.

## 5. Audio architecture

### 5.1 Decision: Media3, not Qt Multimedia

Recommended: ExoPlayer (AndroidX Media3, Apache-2.0, 1.10 was current in March 2026) inside a `MediaLibraryService`, exposed to C++ as `Media3AudioOutput : IAudioOutput`.

Why not keep `QtAudioOutput` and add a thin service around it (option (a) in `docs/mobile-plan.md`):

| Concern | Qt Multimedia on Android (6.12) | Media3 |
|---|---|---|
| Background playback | Not supported. QTBUG-134659 (open, filed against 6.10) asks for it and states that background playback is unavailable on Android and iOS. The Qt Multimedia docs do not mention background, media session or audio focus at all | `MediaSessionService` owns the foreground service and its notification |
| Android 17 audio hardening | Audio from an app without a qualifying foreground service is silenced without an error, for every app on Android 17 regardless of target level. We would have to start and stop a `mediaPlayback` service by hand at exactly the right moments | Android's own guidance says an app using `MediaSessionService` "is not likely to be impacted" |
| Audio focus, calls, navigation prompts | Nothing found in Qt. Hand-written `AudioManager` code | `setAudioAttributes(attrs, true)` handles focus, ducking rules for speech and resume |
| Headphones unplugged | Hand-written `ACTION_AUDIO_BECOMING_NOISY` receiver | `setHandleAudioBecomingNoisy(true)` |
| Wake and Wi-Fi locks | Hand-written | `setWakeMode(C.WAKE_MODE_NETWORK)` |
| Track changes | Two `QMediaPlayer`s, swap on preload (`qtaudiooutput.cpp`), driven from the Qt event loop, which Qt blocks by default when the app is in the background | One playlist, gapless, handled on ExoPlayer's own thread |
| Speed with pitch kept | `pitchCompensation` exists since 6.10 and is "backend dependent"; untested on Android | `setPlaybackParameters`, used by every podcast app |
| Auth on stream URLs | `?token=` in the URL (known gap: token in URLs and in libav logs) | `Authorization` header through `DefaultHttpDataSource.Factory`, so no token in any URL on Android |
| Lock screen, notification, Bluetooth, Android Auto | A separately written session that mirrors a player it does not own | The session wraps the player |
| APK size | Needs Qt Multimedia's FFmpeg libraries per ABI | About 2 to 3 MB of dex; FFmpeg can be left out of the APK (estimate, measure in A0) |

The cost of Media3 is a second audio back end that desktop tests do not cover, about 600 lines of C++ and 1,000 of Java. `IAudioOutput` is ten methods and four signals, and `tests/audio/fakes.h` already shows the contract, so the cost is bounded.

Confidence: high that Qt offers none of the above (Qt docs and the open ticket, checked 2026-12-18); high on the Android 17 rule (Android's behaviour-change page); medium on Media3 details (API names are from the Media3 reference as I know it, not re-fetched one by one; confirm against the 1.10 reference when writing the code).

### 5.2 Pieces

```
Qt thread (C++)                          Android main thread (Java)
----------------                         --------------------------
PlayerController                         PlaybackService : MediaLibraryService
   |  IAudioOutput                          |  owns
   v                                        v
Media3AudioOutput  -- JNI calls -->      PlayerBridge --> ExoPlayer (playlist, focus, noisy, wake)
   ^                                        |
   |  queued signals  <-- JNI natives --    +--> BookPlayer (the Player the session shows)
   |                                              ^
MediaSessionBridge                                |  commands from lock screen, headset, car
   |  IPlatformMediaSession                       |
   v                                              |
AndroidMediaSession -- metadata, state --> BookPlayer state
   ^                                              |
   +----- playRequested, seekByRequested ... <----+
```

- `PlaybackService` (Java) extends `MediaLibraryService`, declared with `foregroundServiceType="mediaPlayback"` and the `FOREGROUND_SERVICE` and `FOREGROUND_SERVICE_MEDIA_PLAYBACK` permissions. Same process as the activity, so its Java can call native methods of the loaded Qt library (Qt's Android services page confirms this for same-process services).
- `ExoPlayer` holds the book's files as a playlist. `IAudioOutput::setSource(url, startMs)` becomes "make this item current at this position"; `preload(url)` becomes "append this item", which gives a real gapless transition instead of the two-player swap. `finished()` is emitted only when the playlist has no next item prepared, which is what `PlayerController::onOutputFinished` expects.
- `BookPlayer` (Java, a `SimpleBasePlayer`) is what the `MediaSession` wraps. It is not ExoPlayer. It presents the current chapter as the timeline (duration is the chapter length, position is the position inside the chapter), with the chapter title as title, the author as artist and the book title as album. Its command handlers do not touch ExoPlayer; they forward to C++ as the `IPlatformMediaSession` signals (`playRequested`, `pauseRequested`, `seekRequested`, `seekByRequested`, `nextRequested`, `previousRequested`). `PlayerController` then acts through `IAudioOutput` as usual. One brain, one path.
- `AndroidMediaSession` (C++) implements `IPlatformMediaSession`: `updateMetadata`, `updatePlayback`, `updatePosition` push state into `BookPlayer`. Cover art comes from `CoverCache` as a file, never a tokenised URL (`MediaSessionBridge::isSafeArtUrl` already enforces this).
- Threading: ExoPlayer is used from the Android main thread only. C++ to Java calls post to the main looper; Java to C++ callbacks are delivered with `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` onto the Qt thread. No shared mutable state.
- Position updates: Java reports the position every 250 ms while the activity is visible and every 1,000 ms otherwise.

### 5.3 Interruptions, mapped onto what `PlayerController` already has

| Event | ExoPlayer does | C++ sees | Result |
|---|---|---|---|
| Phone call, voice assistant (transient focus loss) | Suppresses playback, resumes on regain | `bufferingChanged(true)`, then `false` | Listened time is not accrued (`PlayerController` already excludes buffering); UI shows a paused-by-system state |
| Another media app starts (permanent loss) | Sets play-when-ready false | `pauseRequested` | Normal pause: sync, stop accounting |
| Navigation prompt | For speech content the system pauses rather than ducks (content type speech) | as transient loss | A sentence is not lost under a prompt |
| Headphones unplugged, Bluetooth drops | Pauses | `pauseRequested` | Same as pause |
| Network stall | Buffers | `bufferingChanged` | Existing behaviour |
| Decoder or HTTP error | `onPlayerError` | `errorOccurred` (message sanitised by `PlayerController::sanitize`) | Existing behaviour; a 401 triggers the auth path in section 8 |

So the interface needs no interruption signals; the existing ones carry it.

### 5.4 The Qt event loop in the background

Qt for Android blocks its event loops when the app is suspended unless the manifest sets `android.app.background_running` to `true` (equivalent to `QT_BLOCK_EVENT_LOOPS_WHEN_SUSPENDED=0`; Qt 6.12 manifest docs). Oriel must set it: the 15 second sync, the sleep timer, chapter tracking and `QNetworkAccessManager` all run on that loop. Qt's warning is that the app may crash if it draws after `ApplicationSuspended`. Mitigation: `MobileWindow` stops animations and timers that drive visuals when `Qt.application.state` is not active, and the reader does not render pages while hidden. This is spike question 2.

While playing, the service holds the wake lock through ExoPlayer, so the Qt thread keeps running with the screen off. While paused there is no wake lock and no foreground service after a few minutes; every pause therefore syncs immediately (it already does) and writes the pending store first.

### 5.5 Foreground service lifecycle

Follow Android's rules for the hardening change, which Media3 mostly does for us:

- The service starts when the user presses play in the app (activity visible), so it has while-in-use capability.
- It stays in the foreground through transient interruptions and buffering.
- On pause it leaves the foreground after Media3's default delay, keeping the notification so play still works from it. A play from the notification, a headset button or the lock screen is an explicit user action and may restart it.
- Playback resumption after a reboot or process death (`onPlaybackResumption`) is off in v1: it would need the player without the activity (section 5.6).
- Target API 36 for v1 (Play's requirement for new apps since 2026-08-31). API 37 adds the while-in-use requirement for background audio; the design already meets it, so moving up is a manifest change plus a test pass with `adb shell cmd audio set-enable-hardening throw`.

### 5.6 Process model, swipe-away and Android Auto

v1 is one process: `OrielActivity` (extends `QtActivity`) loads Qt and runs `main()`; `PlaybackService` lives beside it.

Consequence 1, swipe-away. When the user removes the task, the activity is destroyed and, as far as I know, Qt ends the process (from memory of `QtActivity`'s destroy path; spike question 1). Design: `PlaybackService.onTaskRemoved` asks C++ for `PlayerController::stop()` (pause, final sync, close session), waits up to 2 seconds, then stops itself. So swiping Oriel away means "stop", with the position saved. This is a product choice as much as a technical one; some users expect audio to continue. It is listed as an open decision.

Consequence 2, Android Auto. The car connects to the `MediaLibraryService` when the app may not be running, and asks for a browse tree and playback. With the brain in C++ that requires starting Qt without an activity, in practice a headless `QCoreApplication` in the service (Qt supports a service running its own Qt library, by default in a separate process) and the UI talking to it over IPC. That is a real restructuring: `player`, its chapter and bookmark models and the reader's position feed become remote objects. It is deliberately a later milestone, and it is also what would make playback survive swipe-away. Android Auto also only lists apps installed from Play unless the user enables unknown sources in Android Auto's developer settings (from memory, not re-verified), so it depends on the Play decision too.

What v1 still gives in a car: Bluetooth (AVRCP) play, pause, next, previous, title, chapter and position through the media session. That covers most cars.

### 5.7 Headset, Bluetooth and car buttons

- Play/pause: toggles.
- Next and previous: by default skip forward and back by the configured seconds, because audiobook chapters are long and a mis-press that jumps a chapter is costly. Setting switches them to chapter navigation.
- Notification and lock screen: skip back, play/pause, skip forward in the compact view; previous and next chapter added in the expanded view. Seek bar shows the chapter.
- Volume keys: system media volume (the activity sets the media stream as its volume control stream).

### 5.8 Formats

ABS direct-play files (mp3, m4b/m4a AAC, opus, flac, ogg) are within ExoPlayer's default extractors. `forceDirectPlay: true` is already sent, so HLS is not expected. Formats ExoPlayer cannot decode on a given phone (rare: some ALAC or WMA files) fail with a clear error in v1; asking the server to transcode is a later option. Chapters come from the server, not the container, so m4b chapters do not depend on the decoder.

## 6. Storage and downloads

- Location: `QStandardPaths::AppDataLocation` (app-private internal storage). No storage permission, encrypted at rest with the device, removed on uninstall. `DownloadManager::defaultRootDir()` already resolves this. SD card is later.
- Engine: `DownloadManager` unchanged (Range resume, `.part` files, size check, index). It dies with the process and already resumes on the next start.
- Keeping it alive: `DownloadService`, a small Java foreground service of type `dataSync` with a progress notification, started when a download is enqueued while the app is visible and stopped when the queue is empty. It does no I/O itself; it keeps the process in the foreground so the C++ manager keeps running. Android 15 limits `dataSync` services to about 6 hours per 24 hours for apps targeting 35 or higher (from memory); when the system times it out the downloads pause and resume on the next launch. User-initiated data transfer jobs are the long-term replacement.
- Notification permission (Android 13+): requested the first time a download starts, with one sentence of explanation. Media-session notifications do not need it (from memory; confirm in A2).
- Network: Wi-Fi only by default, using `QNetworkInformation::isMetered()`; a per-download "Download now on mobile data" override.
- Space: existing free-space check with `setMinFreeBytes`; raise the floor to 500 MB on phones and show the reason.
- Cover cache: all covers on mobile go through `CoverCache` (header auth), which closes the "covers load with the token in the URL" gap for this platform.
- Backup: `android:allowBackup="false"` in v1. Downloads are large and the token blob cannot be restored anyway (section 7).
- A book downloaded but never played online currently starts offline as one chapter. Fix in A4: the download plan stores `chapters.json` at download time (`OfflineBackend::saveChapters` already has the format).

## 7. Sign-in and token storage

- `AndroidTokenStore : ITokenStore` calls `TokenVault` (Java): an AES-GCM key generated in the Android Keystore (non-exportable), ciphertext and IV in app-private `SharedPreferences`. Read, write, remove, keyed by the same account string as desktop (`<user>@<serverUrl>`, and `bookbridge:<user>` for the BookBridge password).
- Why not QtKeychain: it would have to be cross-built per ABI and audited for what it does on Android, for 120 lines of benefit. `ITokenStore` exists precisely so the store can be swapped. Jetpack's `EncryptedSharedPreferences` is deprecated and is not used.
- A Keystore key does not survive a restore to another device or some lock-screen changes. A decrypt failure is treated as "signed out", not as an error loop.
- The token never appears in a URL on Android (section 5.1 and 6), in logs, or in the media session.
- Plain http: allowed, with the warning in 4.1. The manifest must set `android:usesCleartextTraffic="true"`: Qt's own sockets are not subject to the platform's cleartext policy (assumption, same as the macOS note in `docs/build-macos.md`), but ExoPlayer's HTTP stack is, and a LAN `http://` server is the common self-hosted case.
- HTTPS: Qt for Android does not ship OpenSSL. The APK must include `libssl_3.so` and `libcrypto_3.so` through `QT_ANDROID_EXTRA_LIBS` (Qt's "Adding OpenSSL Support for Android" page), or every https request fails with "TLS initialization failed". This is the first thing A0 checks.
- Private certificate authorities: common in homelabs. Add a network security config that trusts user-installed CAs so ExoPlayer accepts them; whether Qt's TLS backend reads user CAs on Android is unknown (spike question 6). Self-signed certificates without a CA stay unsupported, as on desktop.
- Server auth changes: newer Audiobookshelf releases introduced short-lived access tokens with refresh tokens and marked the old long-lived token as legacy (from memory, not verified against this repo's test server; `docs/api-notes.md` verified only the legacy token). Phones stay signed in for months, so A1 must check this and add refresh if the server offers it.

## 8. Sync correctness

This is where a phone differs most from a desktop: it is offline often, paused for hours, and competes with other devices. All of it is shared C++ and testable on desktop.

### What exists

- Online: `POST /api/session/{id}/sync` every 15 s and on pause, seek and close, with `timeListened` as wall-clock seconds not scaled by rate. Unsent listened time is carried into the next sync.
- Ebook: `EbookPendingStore` writes each position to disk first, uploads when the server accepts, and skips the upload when the server's `lastUpdate` is newer and its location differs.
- Offline audio: `OfflineBackend` keeps the position in `QSettings` and never uploads it (`docs/known-gaps.md`).
- No reopening of an expired session, no handling of a revoked token.

### The `lastUpdate` problem

Audiobookshelf keeps one progress row per user and item, with one `lastUpdate` for everything in it: `currentTime`, `ebookLocation`, `isFinished`. So:

- An audio sync from any device bumps `lastUpdate` and makes an unsent ebook position on this device look superseded, although nobody read anything (this is the limit already noted in `docs/ebook-reader.md`; it applies when the audio and the ebook are the same item).
- The reverse would hit audio if audio used the same rule: reading a page elsewhere would make an offline listening position look stale.
- `lastUpdate` is the server's clock and the save time is the device's. A phone clock that is off by a minute flips the comparison.

### Rule: compare against a baseline, not against clocks

For each item and each field (audio position, ebook location) the pending store keeps:

```
{ itemId, kind: "audio"|"ebook",
  local: { value, savedAtDevice, listenedSec },
  base:  { value, serverLastUpdate },      // what the server had when we last agreed with it
  dirty }
```

On reconnect, read the server row (`GET /api/me/progress/{id}`), then:

1. Server value equals `base.value` (audio within 1 s, ebook same CFI): nobody else moved this field. Upload ours, whatever `lastUpdate` says. This removes both false conflicts above and needs no clock.
2. Server value differs from `base.value` and we are not dirty: take the server's.
3. Both moved: a real conflict. Decide by time, after correcting for skew (below). The later one wins. The loser is kept for 7 days as an alternate, and when the two differ by more than 60 s of audio (or a different chapter of the ebook) the title page and Now Playing show one line: "Resumed from the server (5:40:10, today 08:02). This phone had 5:12:03. Use this phone's." Nothing is lost silently and nothing blocks playback.

`EbookPendingStore::startLocation` and `AbsClient::syncEbookProgress` move to this rule too; today they compare the server's location with ours, which always differs once we have read on.

### Clock skew

Every API response carries an HTTP `Date` header. `AbsClient` keeps `skewMs = serverDate - deviceNow` (smoothed, per server). Device timestamps are converted with it before any comparison in rule 3. Accuracy of about a second is enough, because rule 3 only runs when two devices really both moved.

### Uploading offline listening

- Position: `PATCH /api/me/progress/{id}` with `currentTime`, `progress` and `duration`, the endpoint already used for ebooks (verified live for the ebook fields; the audio fields are documented by the server but UNVERIFIED here until A1 tests them).
- Listening time: Audiobookshelf has a local-session sync endpoint that the official mobile app uses to deliver offline sessions with their `timeListened` (from memory: `POST /api/session/local`; UNVERIFIED). If A1 confirms it against the test server, offline sessions are uploaded through it so listening statistics stay right; if not, v1 uploads the position only and says so in the known gaps.
- A book started offline gets a server session as soon as the server is reachable; the offline session is closed locally and playback continues without a gap.

### Session lifetime

- 404 on sync: the server closed the session (it does after inactivity). Open a new one with `/play`, keep the local position when rule 1 holds, carry the unsent listened time over.
- 401 or 403: stop syncing, keep playing downloaded audio, keep writing the pending store, show "Signed out by the server" with a Sign In action. Never drop the pending store on sign-out failure.
- Server's `currentTime` on `/play` is ahead of or behind ours: same three rules.

### Cadence and battery

- Streaming: sync every 15 s (the radio is on anyway).
- Downloaded playback: write the pending store every 15 s (a small file write), upload every 60 s on Wi-Fi and every 120 s on mobile data, plus on pause, seek, chapter change and close. BookBridge pairing needs fresh positions, not 15 s ones. `PlayerController::Options::syncIntervalMs` becomes adjustable.
- Ebook: unchanged (2.5 s after the last page turn, and on close), plus the one-minute retry.
- App going to the background or being stopped: flush the pending store synchronously and send one sync.

### Tests (desktop, in `tests/api` and `tests/e2e`)

Baseline rule for each of the three cases, both kinds; an audio sync from "another device" must not supersede a dirty ebook position; skewed clocks of plus and minus 10 minutes; session 404 mid-book; 401 mid-book; offline listen then reconnect; two offline devices.

## 9. Reader on phones

`ReaderController` renders the page to an image for a viewport it is given (`setViewport(width, height, dpr)`), so the engine does not care that the screen is small. The work is chrome and input.

- Layout: full screen, page margins 20 dp (phones) to 48 dp (tablets), text column capped at about 38 em on wide screens. Chrome (top bar: back, title, search, bookmark, contents, Aa, Listen; bottom bar: chapter, page x of y, book percentage) is hidden while reading.
- Tap zones: left third goes back, right third goes forward, centre toggles chrome. This differs from desktop (left 30% back, rest forward) because a phone needs a way to bring the chrome back. Swipe left and right also turn pages (the `DragHandler` exists). The desktop's 220 ms wait before a click turns the page exists to tell a double click apart; touch has no double click, so mobile turns at once.
- Left-handed option: "Tap anywhere to go forward" setting, where only the left edge strip goes back.
- Font: Aa sheet with size (the 8 to 40 pt range exists; default 13 pt on phones), serif or sans, theme (Auto, Light, Sepia, Dark). Pinch does not change the font; it is too easy to trigger while turning pages.
- Dark mode: Auto follows the system (`systemDark`). Dark keeps the current page colour, not pure black, to match the app.
- Selection: long press selects the word (exists). The selection bar gets "Sentence" to grow it (`selectSentenceAt`), then Copy, Highlight, Add note. Drag handles are later.
- Links and footnotes: popups become bottom sheets; the external-link confirmation stays.
- Contents, bookmarks, highlights, search results: one bottom sheet with tabs, full height, same data as the desktop popups.
- Keep screen on: while Read Along is following or TTS is speaking, through `PlatformServices`. Plain reading uses the system timeout, since each page turn is a touch.
- Rotation: allowed; the paginator re-flows and positions are layout-independent offsets, so the place is kept.
- Performance: a 1080 x 2400 page at density 3 is a 10 MB image. Render the next page ahead after each turn so turns are instant. EPUB and word-map parsing run on the GUI thread today (a few hundred ms on desktop); measure on the phone in A5 and move to a worker thread if it exceeds 500 ms.

Read Along on a phone: the bottom chrome holds play/pause and skip back, because the transport bar is not on screen. Follow mode, "Jump to audio", "Play from here" and the gap note ("Audio not in text here, holding your place") are the existing controller behaviour. The audio keeps playing with the reader closed or the screen off, as normal playback.

Listen (TTS):

- v1: Qt TextToSpeech's `android` engine, which is the only engine on Android and has no pause/resume capability (Qt 6.12 docs). `TtsReader` already handles engines without native pause by repeating the current sentence on resume. Speech runs while the reader is on screen, with the screen kept on.
- Later, background TTS with a media session: a second `BookPlayer` state ("speaking") in the same `PlaybackService`, so lock-screen and headset play/pause reach `TtsReader`, next and previous move by sentence, the foreground service keeps the process alive, and audio focus is requested around speech. If Qt's engine cannot report utterance completion reliably in the background, replace it with an `AndroidTtsEngine : TtsEngine` over the platform `TextToSpeech` class; the `TtsEngine` interface (nine methods) was made for that.
- Qt TextToSpeech may pull Qt Multimedia into the APK as a dependency (unverified). If it costs more than a few MB, the own engine comes earlier.

## 10. Accessibility

Qt Quick maps `Accessible` properties to Android's accessibility tree, so the desktop rules carry: every icon button has a name, rows read as sentences ("Dune Messiah, by Frank Herbert, 45%, 4 h 56 m left, downloaded"), and `mockups/tests/a11y_lint.py` fails the build when a control lacks one. Extend the lint to `qml/mobile/`.

Additions for TalkBack:

- Custom tappable items declare `Accessible.role` and `Accessible.onPressAction`, since TalkBack activates through the action, not a pointer event.
- `Scrubber` is a slider with increase and decrease actions that step by the skip seconds, and a value text of "12 minutes 4 seconds of 41 minutes, chapter 7".
- The reader page is an image. `ReaderController` gains a `pageText` property so the stage exposes the page as static text, and two actions, next page and previous page. Tap zones are meaningless to a screen-reader user.
- Sheets move focus into themselves on open and return it on close. Page turns and "Jump to audio" are announced (Qt 6.8 added an announce call on `Accessible`; confidence medium).
- Layouts must hold at 200% font scale: titles wrap to two lines, button rows wrap, nothing is clipped. Rendered in the mock harness at scale 1.0, 1.3 and 2.0.
- Colour is never the only signal (download state has text, the current chapter has a mark).
- A real TalkBack pass on a device is an exit criterion for A3 and A5; it cannot be automated here.

## 11. Build and CI

### Toolchain (Qt 6.12 documentation, checked 2026-12-18)

- Qt 6.12 Android kits (`android_arm64_v8a`, `android_x86_64`) plus a host desktop Qt of the same version for `QT_HOST_PATH`. Install with the online installer or `aqt` (check `aqt list-qt` for 6.12 first).
- JDK 21, NDK r30 (30.0.16248370), Gradle 9.5.1 with AGP 9.2.1 (from Qt's template), SDK platform and build-tools 37 (from the Qt prerequisites page fetched for `docs/mobile-plan.md`).
- Supported targets: Android 9 (API 28) to Android 17 (API 37). `minSdk` 28, `targetSdk` 36 for v1, compile SDK 37.
- 16 KB page sizes are supported since Qt 6.9.3 (Play requires this).
- OpenSSL 3 libraries for Android, added with `QT_ANDROID_EXTRA_LIBS`.

### CMake

- New presets `android-arm64` and `android-x86_64` in `CMakePresets.json`, using Qt's toolchain file, `ABP_BUILD_TESTS=OFF`, `ABP_TTS=AUTO`.
- `if(ANDROID)` block in `CMakeLists.txt`: `QT_ANDROID_PACKAGE_SOURCE_DIR` pointing at `packaging/android`, version name from `ABP_VERSION`, a version code derived from it, min and target SDK, extra libs. The desktop-only properties (`WIN32_EXECUTABLE`, `MACOSX_BUNDLE`, install rules) move under their own conditions.
- `packaging/android/` holds `AndroidManifest.xml`, `build.gradle` (Qt's template plus the two Media3 dependencies, `media3-exoplayer` and `media3-session`), `res/` (adaptive icon, notification icon, `network_security_config.xml`), and `src/` for the Java. The copied Gradle template must be refreshed from the Qt kit on every Qt upgrade; note it in `docs/build-android.md`.
- QML lists: `qml/components` and `qml/views` shared, `qml/AppWindow.qml` and desktop-only components in the desktop list, `qml/mobile/**` in the mobile list. Desktop does not ship mobile QML and the reverse, except in the mock harness, which loads both.
- Plugins: exclude the Qt Multimedia FFmpeg plugin and libraries from the APK if Qt Multimedia comes in at all (through Qt TextToSpeech). Use Quick Controls `Basic` only, so Material, Universal and Imagine are not deployed.

### APK size (estimates, measure in A0)

One ABI, release: Qt Core, Gui, Network, Qml, Quick, Quick Controls Basic and their plugins about 20 to 28 MB of `.so` before compression, OpenSSL about 4 MB, Media3 2 to 3 MB of dex, Oriel's own library 3 to 5 MB. Expected download: 22 to 32 MB for arm64. The macOS dmg is 57 MB for comparison. Release builds are arm64-v8a only; 32-bit ARM is left out (a device that runs Android 9 or later and is 32-bit only is rare, and it would add a third of the size to a universal APK). x86_64 is built for the emulator and CI, not shipped.

### Signing and packages

- One release keystore, created by the maintainer, kept off the repo and backed up. Passwords come from environment variables at build time, never from files in the tree and never echoed.
- Direct APK: signed with that key (`apk` target, then `apksigner`, or Qt's sign option).
- Play: AAB (`aab` target). Enrol in Play App Signing with the same key supplied as the app signing key, so a user can move between the direct APK and the Play build without uninstalling. This choice is made once at enrolment.
- Application id: permanent on Play once published. `org.oriel.client` is the current desktop bundle id, with the repo's own note that it should change once a domain or handle is chosen. Settle it before A6 (open decision).

### Distribution

| Channel | Verdict | Notes |
|---|---|---|
| APK on the release page | First | Works with Obtainium. Google's developer verification (live in four countries since 2026-09-30, wider later, with an "advanced flow" for installing from unverified developers and a free limited-distribution tier of up to 20 devices) can affect sideloading; re-check before A6 |
| Own F-Droid-style repo, or IzzyOnDroid | Second | Both take prebuilt APKs. No Google libraries are in the app (Media3 is plain AndroidX), which keeps this open |
| F-Droid main repo | Not planned | Requires building everything from source on their infrastructure, including Qt 6.12; no precedent recipe was found (UNVERIFIED) |
| Google Play | In parallel | $25 once. New personal accounts need a closed test with 12 testers for 14 days. Declare the `mediaPlayback` and `dataSync` foreground-service types with a short video, fill the data-safety form (no data collected; credentials go only to the user's own server), target API 36 |

### Licence compliance (same approach as desktop, no legal conclusion)

- Qt stays dynamically linked: the APK carries Qt as separate `lib/arm64-v8a/libQt6*.so` files, unmodified, from Qt's official open-source binaries. Rule 1 in `docs/licensing.md` (no static Qt) holds on Android.
- The user's ability to replace Qt: Oriel is MIT and public, the exact Qt version is stated in the release notes, and `docs/build-android.md` gives the steps to rebuild or repackage the APK with another Qt build and sign it with one's own key. A re-signed APK installs as a fresh install, since Android ties updates to the signing key. Whether that satisfies the LGPL's installation-information wording for a store-signed app is the same kind of question `docs/licensing.md` already lists as not legally concluded.
- Notices: `THIRD-PARTY-NOTICES.md` gains rows for AndroidX Media3 (Apache-2.0), OpenSSL 3 (Apache-2.0) and, if used, Qt TextToSpeech's Android engine. The file is already compiled into the app and shown under Settings, About, Licences. Add `LICENSES/Apache-2.0.txt`.
- FFmpeg: not shipped on Android under this design, which removes the GPL-FFmpeg check for this platform. If Qt Multimedia's FFmpeg does end up in the APK, run `packaging/check-ffmpeg-license.sh` on the unpacked APK.
- Brand: the Play listing and README follow `docs/brand.md` (descriptive use of "Audiobookshelf", no logo, not in the app name).

### CI

`.github/workflows/ci.yml` exists but has never run and pins Qt 6.8.3. Add, in this order:

1. `android-build` job: install the Qt 6.12 Android kit and host Qt, JDK 21, NDK; configure `android-x86_64`; build the debug APK; run Android lint and the Java unit tests; upload the APK as an artifact. No device.
2. `mock-mobile` step in the Linux job: render the mobile scenes and run the mobile behaviour tests offscreen (section 12). This is the check that catches most UI regressions and needs no emulator.
3. Later, nightly: an x86_64 emulator job (needs KVM on the runner) that runs the smoke script in section 12.

Local builds follow the repo rule: `nice -n 19 ionice -c3`, two jobs, on the larger Linux build machine rather than a small one. Gradle downloads its dependencies on first use; that is the one network step in the build.

## 12. Testing

### Automated on a desktop, no phone

- All existing `ctest` suites: the logic is the same code.
- New sync tests from section 8.
- `IAudioOutput` contract test: lift the behaviour checks out of `tests/audio/tst_qtoutput.cpp` into a suite that runs against any output. On desktop it runs against `QtAudioOutput`; on a device it runs against `Media3AudioOutput` (below).
- Mock UI: `mockups/render.sh` gains mobile scenes (home, library grid and list, title page with one, two and three formats, mini player, Now Playing, speed and sleep sheets, downloads, settings, login errors, reader with chrome shown and hidden, Read Along with the gap note) at 360 x 800, 412 x 915 and 800 x 1280, light and dark, font scale 1.0, 1.3 and 2.0. `render.sh` already fails on any QML warning.
- `mockups/tests/tst_ui.qml` gains mobile behaviour tests against the mock layer: navigation stack and back, sheet open and close, long press, tap zones, filter chips.
- `a11y_lint.py` over `qml/mobile/`.
- Java unit tests for `BookPlayer` (chapter timeline mapping, command forwarding) with plain JUnit.

### Automated on an emulator (x86_64, API 28, 34 and 37 images)

Driven by `adb` from a script, against a mock server on the host (`10.0.2.2`):

- Install, launch, sign in, start a book.
- `adb shell input keyevent KEYCODE_MEDIA_PLAY_PAUSE`, `KEYCODE_MEDIA_NEXT`, then assert state, metadata and position from `adb shell dumpsys media_session`.
- Screen off for 10 minutes, assert the position advanced and the mock server received syncs.
- `adb emu gsm call` and `gsm cancel` for a call interruption; assert pause and resume.
- `adb shell dumpsys deviceidle force-idle` for Doze.
- `adb shell cmd audio set-enable-hardening throw` on the API 37 image.
- Developer option "Don't keep activities", then return to the app.
- `am force-stop` during playback, relaunch, assert the pending store is uploaded.
- The `IAudioOutput` contract test as a Qt Test APK through Qt's `androidtestrunner`.
- Screenshots with `adb exec-out screencap -p` for the record, not for pixel diffs.

The emulator does not prove Bluetooth, real audio focus between apps, OEM battery killers or sound quality.

### Real-device checklist (the maintainer, at A2, A4, A5 and before release)

1. Sign in over https and over LAN http; sign in with a private CA if available.
2. Play for 3 hours with the screen off; note battery use. Repeat with a downloaded book in aeroplane mode.
3. Bluetooth headset: play/pause, next, previous, reconnect after going out of range.
4. Car Bluetooth: title, chapter and position on the car display; steering-wheel buttons.
5. Wired headphones unplugged during playback: pauses.
6. Incoming call, alarm, navigation prompt, a voice message in another app: pause or duck, then resume.
7. Lock screen and notification: all buttons, scrubbing, cover art.
8. Speed 1.5x and 2.5x: no pitch change, no artefacts.
9. Sleep timer 15 minutes with the screen off: fades and pauses; end-of-chapter variant.
10. Leave paused overnight, press play from the lock screen in the morning.
11. Walk from Wi-Fi to mobile data mid-stream.
12. Listen offline for an hour, reconnect: server shows the position; listen on desktop in between and check the conflict line.
13. Download a large book with the screen off; kill the app mid-download and relaunch.
14. Swipe the app away while playing: stops, position saved.
15. Phone with aggressive battery management (if one is available): does playback survive 30 minutes.
16. Reader: page turns by tap and swipe, font sizes, dark and sepia, rotation, search, highlight, footnote, external link.
17. Read Along: highlight keeps up by ear for 10 minutes, including one gap.
18. Listen (TTS): speaks, turns pages, pause and resume.
19. TalkBack: complete sign-in, start a book, change speed, set a sleep timer, turn a page.
20. Font scale 200%, dark mode, split screen, a tablet if available.

## 13. Risks

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R1 | Qt event loop in the background (`background_running`) crashes or stalls on some devices | Medium | High | Spike question 2 in A0; stop all visual timers when not active; fallback is moving sync and timers into the service process (the headless design) |
| R2 | Swipe-away kills playback in a way users dislike, or the final sync does not get out in time | Medium | Medium | Pending store is written before every sync, so the position is never lost, only delayed; headless player later |
| R3 | JNI bridge bugs: threading, lifetime after activity recreation, double sessions | Medium | High | One-directional queues, no shared state, contract test on device, "Don't keep activities" in the emulator script |
| R4 | OEM battery managers kill the foreground service | Medium | Medium | Correct service type and notification; Battery help page; nothing more is possible from an app |
| R5 | Server auth model changed (refresh tokens) and long-lived phone sessions break | Medium | High | Verify in A1; add refresh; 401 path keeps offline playback working |
| R6 | Offline upload endpoints behave differently from memory | Medium | Medium | A1 verifies live before the design depends on them; position-only upload is the fallback |
| R7 | Phone UI drifts into a generic look, or cannot be judged without a device | Medium | Medium | `Basic` style and own `Theme` only; mock renders reviewed at each milestone; device screenshots from the maintainer |
| R8 | TLS on Android: missing OpenSSL, private CAs | High at first | Medium | First check in A0; documented in the build guide |
| R9 | Play closed-test rule and developer verification delay release | Medium | Low | Direct APK first |
| R10 | Qt upgrade breaks the copied Gradle template or NDK pin | Low | Low | Pin Qt per release; refresh step documented |
| R11 | Reader rendering too slow or memory-heavy on mid-range phones | Low | Medium | Measure in A5; pre-render one page only; worker thread for parsing |
| R12 | Desktop work keeps changing `PlayerController` and `AppWindow` under the mobile branch | Medium | Medium | A1 lands the shared changes on master first; mobile QML lives in its own directory |

## 14. Milestones in detail

### A0. Toolchain and spike (3-5 days)

Install the kits, NDK and OpenSSL on the Linux build machine. Build the unchanged app (desktop compact shell, `QtAudioOutput`) to an APK just to prove the pipeline. Write a throwaway `PlaybackService` with ExoPlayer and one JNI call each way. Answer:

1. What happens to the process when the task is swiped away while the service is in the foreground? Can `onTaskRemoved` get a final sync out?
2. With `android.app.background_running` true, do timers and `QNetworkAccessManager` keep running for 30 minutes with the screen off, and does anything draw or crash?
3. Does `SystemPalette` with the `Basic` style follow Android light and dark, or does `Theme` need its own token sets?
4. Does the system font scale reach `Qt.application.font`?
5. APK size with and without Qt TextToSpeech and Qt Multimedia.
6. Does https work with the bundled OpenSSL, and are user-installed CAs trusted?

Exit: the table at the top. If question 2 fails badly, stop and switch to the headless-player design before A2.

### A1. Shared groundwork and sync fixes (5-8 days)

Everything in "Changed in shared code" (section 2) and all of section 8, on master, with tests, verified against the live test server where the design depends on an endpoint. Desktop benefits immediately: offline positions upload, expired sessions reopen.

### A2. Playback core (8-12 days)

`PlaybackService`, `PlayerBridge`, `BookPlayer`, `Media3AudioOutput`, `AndroidMediaSession`, `AndroidTokenStore`, manifest and Gradle. UI is the existing desktop shell in its compact mode: ugly on a phone but complete, so audio can be used daily while the phone UI is built. Exit: device checklist items 1 to 11 and 14.

### A3. Phone UI (10-16 days)

`qml/mobile/**`, the component adaptations, mock scenes and tests, safe areas, back handling, tablets by size class. Exit: all screens with real data, renders reviewed, TalkBack items of the checklist.

### A4. Downloads and offline (4-7 days)

`DownloadService`, notification permission flow, Wi-Fi only, storage bar, chapters stored at download time, covers through the cache. Exit: checklist items 12 and 13.

### A5. Reader (6-9 days)

`components/ReaderStage.qml` extraction, `mobile/ReaderPage.qml`, sheets, tap zones, `pageText`, Read Along transport, Listen with the screen on, performance measurements. Exit: checklist items 16 to 19.

### A6. Release (4-6 days, plus the Play test period)

Adaptive icon (the current icon is placeholder artwork, a release blocker already listed in `docs/known-gaps.md`), signing, AAB, Play listing and closed test, release APK, `docs/build-android.md`, notices, changelog section.

### Later: headless player and Android Auto (8-14 days)

Player, client and sync in a service process that starts without the activity; UI as a client of it; browse tree (Continue, Downloaded, Library by author and series) for `MediaLibrarySession`; playback resumption. Then Android Auto's manifest entries and car quality checks.

## 15. Assumptions and unverified points

- Qt ends the process when the activity is destroyed (memory of Qt's Android activity code; spike question 1).
- Qt's own networking is not subject to Android's cleartext policy (inferred from how Qt networking works; the manifest flag is set anyway for ExoPlayer).
- Media-session notifications are exempt from the Android 13 notification permission; `dataSync` services are limited to about 6 hours a day on Android 15 and later; Android Auto lists only Play-installed apps by default. All from memory.
- Media3 class and method names are from memory of the library's reference, not re-fetched; Media3 1.10 as the current version is from a March 2026 announcement.
- `SafeArea` (Qt 6.9) and the `Accessible` announce call (Qt 6.8) exist as described.
- Audiobookshelf's refresh-token auth and local-session sync endpoint (memory; verify in A1).
- Size and effort numbers are estimates.
- The maintainer has an Android phone on Android 9 or later for the device checklist (stated in `docs/mobile-plan.md`).

Sources checked on 2026-12-18: Qt 6.12 pages for Android (`doc.qt.io/qt-6/android.html`), Android services, the Android manifest configuration, Qt Multimedia overview, `QMediaPlayer`, Qt TextToSpeech engines; QTBUG-134659 (search summary of the ticket); Android's "Background audio hardening" page for Android 17; Android for Cars media pages; Play's target API requirement page (search summary); the Media3 1.10 announcement (search summary).
