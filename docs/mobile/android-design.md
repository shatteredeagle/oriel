# Oriel for Android: design

Status: design only, written 2026-12-18, revised the same day for two maintainer decisions: a headless Media3 player service from the start, and Android Auto as a required v1 feature. No app code was written or built for it. It builds on `docs/mobile-plan.md` (research, licensing, market) and replaces that plan's engine recommendation and phase list. Effort is in focused-agent-days (one agent, one full day, not waiting on hardware), judged, not measured. Not legal advice.

## Summary

1. Android first, same Qt 6 / QML app, new phone shell in `qml/mobile/`, a small Java layer. No second codebase.
2. Audio is Media3 (ExoPlayer inside a `MediaLibraryService`), not Qt Multimedia. The service is headless: it owns the player, queue, sync timers and the Audiobookshelf session, so playback survives swiping the app away and Android Auto can start it with no Activity.
3. Recommended split (section 15): the existing C++ core (`PlayerController`, `AbsClient`, pending store, downloads, catalog) runs headless inside the service process; Java is only the Media3 shell around it; the Qt UI becomes a client of that core. No Kotlin port of the ABS client, so the sync and offline-queue rules exist once. A0 decides between this and a Java port of the core, which is the fallback.
4. Android Auto is required in v1 (section 16): a four-tab browse tree (Continue Listening, Recently Added, Library, Downloads) served from a disk snapshot so it works offline and cold, voice "play X" through Assistant, custom actions (speed, sleep timer, bookmark, 30 s skips), audiobook only (no reader, no TTS in the car).
5. Auto needs Play distribution for most users (sideloaded builds work only with Android Auto's developer "unknown sources" option) and passes an extra manual Play review. Updates to the app are held until the car review passes, so Auto is a release gate, not a feature flag.
6. `PlayerController` stays the only brain. Sync is fixed in shared code first: offline positions upload, conflicts are decided against a baseline, expired sessions reopen.
7. Phone UI: bottom tabs, mini player, Now Playing sheet, title page, reader inside touch chrome. Token in an Android Keystore store behind `ITokenStore`.
8. Distribution: signed APK on the release page plus a Play closed test, one signing key. Qt stays dynamically linked.
9. Qt 6.12 on mobile; Android 9 (API 28) to 17 (API 37); arm64 release.
10. About 62 to 97 days to a public v1 (A0 to A7), up from 40 to 63. Daily-usable on the phone after A2 (28 to 43 days); usable in the car after A3 (35 to 54 days). Android Auto is a stated non-goal on Android Automotive OS.

## Milestones

| # | Milestone | Days | Exit criterion |
|---|---|---|---|
| A0 | Toolchain and spike | 4-6 | Existing app runs on the phone; a throwaway Media3 service plays a server track 30 min screen-off; the eight spike questions (section 14) are answered, including headless Qt in a service and swipe-away. Decides core option Q or K (section 15) |
| A1 | Shared groundwork, sync fixes, headless-capable core | 8-13 | Desktop tests unchanged; offline positions upload; conflict and session-reopen tests pass; `AppContext` splits into a UI-free `OrielCore` plus UI glue; browse snapshot writer exists and is tested on desktop |
| A2 | Headless playback service (**daily-usable on the phone**) | 16-24 | Core runs in the service with no Activity; swipe-away keeps playing; UI is a client over IPC (desktop compact shell as temporary UI); hours of screen-off playback, calls, Bluetooth, lock screen, sleep timer |
| A3 | Android Auto (**usable in the car**) | 7-11 | Passes the Desktop Head Unit and Media Controller Test checks in section 16, cold start with no Activity, offline root works, voice "play X" works; internal-track build tried in a real car |
| A4 | Phone UI | 11-17 | All phone screens with real data over the IPC client; mock renders at three sizes in light and dark; TalkBack pass |
| A5 | Downloads and offline | 5-8 | Download with the screen off, aeroplane-mode playback on the phone and in the car, positions reach the server afterwards |
| A6 | Reader on phones | 6-10 | Read, Read Along and Listen (TTS) usable one-handed on a 6 inch phone; ebook position written by the UI process and audio by the service without clashing |
| A7 | Release | 5-8 (+14 calendar days Play closed test, plus the car review wait) | Signed APK on the release page, AAB in Play closed testing with Android Auto declared and car review passed, notices and build docs complete |
| later | Background TTS, widgets, SD card, two-page tablets | 8-14 | separate decision |

Total A0 to A7: 62 to 97 days (the previous plan, one process and no Auto, was 40 to 63; the earlier estimate of +8 to 14 for headless alone was too low because it did not count the UI client layer). Android Automotive OS is not part of this plan.

## 1. Product scope

### v1 (A0 to A7)

- Sign in to one server (address, user, password), token in the Android Keystore.
- One entry per title, as on desktop (`LibraryCatalog`, `mergeEditions`): Listen, Read, Read Along on one title page.
- Streaming and downloaded playback from a headless service: it keeps playing after the app is swiped away, with lock-screen, notification, headset and car Bluetooth controls.
- Android Auto: browse, search by voice, play, and control the book from the car screen (section 16). Audiobooks only.
- Chapters, speed (pitch kept), skip, sleep timer (minutes or end of chapter, with fade), server bookmarks.
- Progress sync that is correct across devices and across offline periods.
- Downloads of audio and EPUB to app-private storage, Wi-Fi only by default.
- EPUB reader with CFI progress sync, Read Along (BookBridge word map, gap hold), reader bookmarks and highlights, search.
- Listen (TTS) while the reader is on screen.
- TalkBack support, system dark mode, font scale.
- Phones and tablets (tablets get a navigation rail and wider layouts, not a different app).

### Later, in rough order

- Listen (TTS) in the background with its own media session.
- Home-screen widget, quick-settings tile, notification bookmark action.
- Downloads to an SD card; user-initiated data transfer jobs instead of a foreground service.
- Two-page reader spread on tablets, page-turn animation, volume-key page turns.
- Automatic rewind after long pauses, shake to extend the sleep timer.
- Multiple servers or accounts.

### Not planned

Podcasts (not in `SPEC.md`), Android Automotive OS (section 16.10), Chromecast (needs Google Play Services, which would close the F-Droid route), Wear OS, PDF, the ebook reader or TTS in the car.

## 2. What is shared and what is new

Sizes are from the repo today (`wc -l`).

### Shared unchanged (C++)

`src/api/**` (client, models, catalog, merge, cover cache, ebook pending store), `src/downloads/**`, `src/reader/**` (EPUB, paginator, CFI, word map, alignment, gap hold, search, annotations, `TtsReader`), `src/app/app_context.*`, `offline_backend.*`, `downloads_controller.*`, and `src/audio/playercontroller.*`. That is roughly 9,000 of the 9,600 lines of C++. `AppOptions` already takes an injected `IAudioOutput` and `ITokenStore`, so Android plugs in without touching the audio and token side of `AppContext`. The headless service does need `AppContext` split in two (A1): a UI-free `OrielCore` that the service hosts, and the QML-facing glue (section 15).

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
| `src/app/main.cpp` | Mobile branch: style `Basic`, no portable mode, no dev screenshot driver, picks the mobile shell; a second entry point (`core_main`) for the headless service |
| `src/app/app_context.*` | Split into `OrielCore` (client, catalog, player, downloads, pending stores, no QML) and UI glue; the core also writes the browse snapshot (section 16.3) |
| `src/api/library_catalog.*` | Persist the merged catalog to disk (needed for cold-start browse and offline Auto); expose a `search(query)` that resolves a spoken title, author or series |
| `CMakeLists.txt` | QML file lists split into shared, desktop and mobile; `if(ANDROID)` packaging block; `ABP_BUILD_TESTS` default off on Android |

### New for Android

| Piece | Where | Size guess |
|---|---|---|
| `Media3AudioOutput` (`IAudioOutput` over JNI) | `src/audio/platform/android/media3output.{h,cpp}` | 350 lines C++ |
| `AndroidMediaSession` (`IPlatformMediaSession` over JNI) | `src/audio/platform/android/mediasession_android.{h,cpp}` | 250 lines C++ |
| `AndroidTokenStore` (`ITokenStore`) | `src/api/platform/android/token_store_android.cpp` | 120 lines C++ |
| `PlatformServices` (keep screen on, metered network, safe areas, share, open settings) | `src/app/platform_services.{h,cpp}` plus per-OS files | 250 lines C++ |
| `PlaybackService` (`MediaLibraryService`), `LibraryCallback` (browse, search, resumption), `BookPlayer`, `PlayerBridge`, `CoverProvider`, `TokenVault`, `DownloadService`, `OrielActivity`, `CoreHost` (starts the headless Qt core) | `packaging/android/src/org/.../*.java` | 2,200 to 3,000 lines Java |
| `CoreClient` (UI-side proxies for `player`, `library`, `session`, `downloads`) and the IPC protocol | `src/app/remote/` | 1,500 to 2,500 lines C++ |
| Manifest, Gradle file, resources, icons | `packaging/android/` | small |
| Phone shell | `qml/mobile/**` | 3,000 to 4,000 lines QML |

Java, not Kotlin: Media3 is a Java API, Qt's Gradle template compiles Java out of the box, and the layer stays thin because the logic is in C++. Android's Auto samples are Kotlin, but they translate line for line. If option K (section 15) is chosen, the larger Java layer would justify switching to Kotlin; decide then.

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

### As built in A4 (M1: shell, navigation, Home, Downloads, Settings, Login)

Files are in `qml/mobile/`; `qml/Main.qml` picks `MobileWindow` on Android and iOS, or when the environment has `ORIEL_UI=mobile` (`main.cpp` publishes it as the context property `oriel_ui`; an `Instantiator` creates exactly one of `AppWindow` or `MobileWindow`). `qml/mock/MockMobileMain.qml` is the mobile twin of `MockMain.qml`: `qml qml/mock/MockMobileMain.qml` opens the phone shell on mock data in a desktop window, and `mockups/render-mobile.sh` renders it (`mockups/mobile/`, scenes are JSON in `mockups/render/scenes/`).

- **Size classes.** `Theme.sizeClass` is `compact` under 600 dp, `medium` from 600, `expanded` from 840 (`Theme.windowWidth` follows the window). Compact has the bottom `PhoneTabBar` (it is not called `TabBar`: the Quick Controls type of that name would shadow it); medium and expanded have the `NavRail` and the MiniPlayer spanning the full width under it.
- **Tabs.** Home, Library, Downloads, Settings (the fourth is labelled Settings, not More: it is the settings page). One `StackView` per tab, created once, so a tab keeps its place. Tapping the active tab pops to its root; at the root, scrolls to the top (`scrollToTop()` on the page); a second tap on Library within 1.5 s calls `focusSearch()`.
- **Back.** `MobileWindow.handleBack()` closes the top sheet first, then pops the current tab's stack, and returns false at a tab root so the system leaves the app (playback continues in the service). A sheet is drawn above the page it belongs to, so it has to close before the page pops; this is the one deviation from the order written in section 3. It is wired to `Keys.onBackPressed` (Android's back button) and Escape (desktop window).
- **Sheets.** `win.openSheet(component, props)` instantiates a `BottomSheet` root in the sheet host, opens it and destroys it after it closed. The scrim, a tap on the handle, a swipe down on the handle area and back close it. `ConfirmSheet` and `ChoiceSheet` replace modal dialogs and combo boxes on the phone. `win.showSnackbar(text, action, callback)` has one bar above the MiniPlayer.
- **Theme.** `Theme.isMobile` (set by `MobileWindow`) switches every colour from `SystemPalette` to the explicit `lightTokens` / `darkTokens`, chosen by `Qt.styleHints.colorScheme` (or `MobileWindow.colorScheme`, which tests and renders force); the window palette is filled from the same tokens so Quick Controls match. Desktop never sets `isMobile`, so its colours, sizes and fonts do not change. `Theme.fontScale` (default 1.0, C++ can set it from Android's configuration) multiplies the base size; `MobileWindow.font` follows it. Tab labels cap at 1.3 x.
- **Safe areas.** `shell.SafeArea.margins` (Qt 6.9 and later, present in 6.12) feeds `Theme.safeTop/Bottom/Left/Right`; top bars, the tab bar, sheets and the login form use them. `MobileWindow.insetsOverride` replaces them for renders and tests.
- **Home** keeps its rows from the model roles only (a `DelegateModel`, like `AppWindow`'s counters): Continue (up to 10; the loaded book first, then by the `lastUpdate` role, else model order), Downloaded, Recently added. Pull down or the Refresh button calls `session.refresh()`, else `library.refresh()`, else `session.selectLibrary(currentLibraryId)`.
- **Downloads.** A removal (swipe, or the trash button) hides the row, shows "Removed X, Undo" and deletes after 8 s; a second removal commits the first. Remove All and Sign Out ask in a bottom sheet.
- **Settings.** Rows are 56 dp. Skip back and forward, default speed, default sleep timer and cache limit are live. Headset next/previous mode, pause on unplug and Wi-Fi only are stored in `Prefs` (`headsetButtons`, `pauseOnUnplug`, `wifiOnly`) and now pushed to the core (15.8); the battery button opens the system app-info page on Android. Reader font, theme and keep-screen-on are shown as not available yet.
- **C++ it needed, done in the glue step (15.8)**: `library.refresh()`, the `lastUpdate` role, `downloads.freeBytes` / `deviceBytes` / `waitingForWifi`, applying the stored settings, and `platform` (font scale, app-info page). Still open: the project's public source URL for About (`SettingsPage.sourceUrl`).

## 4. Screens

### 4.1 Sign in (`LoginView`, adapted)

Address, user, password, Sign In. The address field uses URL input hints and no auto-capitalisation. If the address starts with `http://` a line under the field says the connection is not encrypted and anyone on the network can read the password; signing in is still allowed, because many servers are LAN-only. The four existing login errors stay. On first successful sign-in the token goes to the Keystore store and the password is dropped.

### 4.2 Home

Sections: Continue (up to 10 titles, large covers, progress line, "Listened 40% · Read 12%"), Downloaded (if any), Recently added. A tap on a Continue item with audio starts playback at once and opens nothing; a tap on the text area opens the title page. Pull down refreshes the catalog (`LibraryCatalog.refresh()`).

### 4.3 Library

As built (A4, M2; `qml/mobile/LibraryPage.qml`, `GroupList.qml`, `SortSheet.qml`, `LibrarySheet.qml`, `BookSheet.qml`):

- Top bar, 56 dp: title (the library name, with a drop-down arrow when `session.libraries` has two or more, opening `LibrarySheet`), search, sort, grid/list toggle. Search turns the bar into a text field with a back arrow; the same words feed Books, Series and Authors, and Books understands `format:ebook` and `format:audio` as on desktop. A filtered page (series or author, pushed by `win.openGroup`) shows a back arrow and the name instead of the segmented switch.
- Segmented switch Books / Series / Authors under the bar; filter chips under it on Books: All, In progress, Not started, Finished, Downloaded (a download finishing or being removed updates the list while the chip is on).
- Grid (default): 3 columns on phones, `max(4, width / 150)` from 600 dp; cover, title (up to two lines) and author. The cover carries a progress line, a format badge (headphones, book or both) and a download mark. List: 72 dp rows with a 56 dp cover, title, author, a line with the format glyphs, the download mark and the status text ("Listened 40% · Read 12%", "Finished", "Ebook"), and a visible three-dot button (48 dp) that opens the same sheet as a long press.
- Tap opens the title page (`win.openBook`); long press or the three dots open `BookSheet`.
- Sort sheet: the six desktop keys (Title, Author, Series, Date Added, Progress, Duration) and Ascending/Descending, one tap applies and closes. The order is kept in `Prefs` and applied to `library.sortKey/sortDescending`.
- A series page sorts by series (volume order) while it is open and puts the previous order back when it is closed.
- `BookSheet` has the entries of `components/BookMenu.qml` and leaves out what the backend cannot do exactly like it: Listen (not for ebook-only), Read (with an ebook), Read Along (audio plus ebook), Download / Cancel / Remove Download, Download / Cancel / Remove Ebook Download (audiobook with an ebook), Show Books by (author), Show Series. No `downloads` object means no download entries.
- Series and Authors: `GroupList` rows (72 dp) with a strip of up to three overlapping covers (four from 600 dp), name, context line and book count; a row calls `win.openGroup`.
- Empty states use `EmptyState`: no books, no results for the search, a chip with nothing in it ("Show all books"), loading and error (`library.loading` / `library.error` when the model has them, "Try again" calls `library.refresh()` when it exists).

### 4.4 Title page (`mobile/BookPage.qml`, new)

Desktop has no title page (context menu plus Now Playing). Phones need one, because there is no right click and a tap must not always start audio.

- Cover, title, author (tappable), narrator, series (tappable), duration, format glyphs.
- Primary button, full width, thumb height: "Continue · 5:12:03 left" or "Listen". Under it, as equal secondary buttons where they apply: "Read" (shows "12%" when started) and "Read Along" (only when `reader.available` for this book, as today).
- Download row: "Audio · 412 MB" and "Ebook · 1.2 MB" each with a state (Download, 42%, Downloaded, Remove).
- Status line: "Listened 40% · Read 12%", finished flag, and the conflict notice from section 8 when there is one.
- Chapters (collapsed to the current one plus two neighbours, expandable), description, bookmarks count.
- Data: `LibraryModel` roles for the header, `AbsClient::fetchItemDetail` for chapters and description, `DownloadsController.stateOf` for download state.

As built (A4, M2):

- Layout as above, one column; from a 840 dp window two columns (header, buttons and downloads on the left, chapters, bookmarks and description on the right). A 56 dp bar has the back arrow and a three-dot button that opens `BookSheet`.
- Primary button: audiobooks "Listen", "Continue · 5:12:03 left" (position of the loaded book, else saved progress), "Listen again" when finished, "Pause" while this book plays; it starts playback through `player.loadBook/setRate/play` (the desktop `openBook` steps) and then asks `win.openNowPlaying()`. Ebook-only titles have "Read" or "Continue reading · 34%" as the primary button and no secondary row. Audio plus ebook: "Read · 12%" always, "Read Along" only when this book is the loaded one and `reader.available`.
- Download rows: "Audio" (key `bookId`) and "Ebook" (`downloads.ebookKey(ebookItemId)`), each with the state text (Not downloaded, Queued, 42%, Downloaded, Failed) and one button (Download, Cancel, Remove, Retry). The size is shown once the download exists (from the downloads model); before that it is not guessed.
- Chapters: the loaded book's `player.chapters`, or `library.itemDetail(bookId).chapters` when the library offers it (see below). Three rows (the current chapter and one neighbour each side; the first three at the start), "Show all N chapters" expands. A chapter row starts playback from there. Description collapses to six lines with Show more. The bookmark count (loaded book only) opens Now Playing.
- Author and series are 48 dp links through `win.openGroup`; a series shows "Oz · Book 3".
- Item detail is not exposed to QML by the C++ model yet. The page calls `library.itemDetail(bookId)` if it is a function (an object `{ description, chapters: [{ title, startSec, endSec }] }`, or null while loading) and reloads on a `library.itemDetailReady(bookId)` signal; `qml/mock/MockLibrary.qml` implements it. Until the real model has it, the real app shows chapters only for the loaded book and no description.
- Not built: the section 8 conflict notice (no QML-visible source for it yet).

### 4.5 Now Playing (`mobile/NowPlayingSheet.qml`)

Top to bottom: collapse handle, cover (shrinks on short screens), title and chapter title, chapter scrubber with elapsed and remaining for the chapter, a thin whole-book progress line with "5:12:03 of 12:40:11", transport row, then a row of four: speed, sleep, bookmark, chapters.

- Transport row, all in the lower third: previous chapter, skip back (shows the configured seconds), play/pause (72 dp), skip forward, next chapter.
- The scrubber covers the current chapter, not the book. A 12 hour book on a 300 dp slider is unusable; chapter length is the right scale. The book line below it is display only. Seeking across the book is done through the chapter list.
- Speed sheet: presets (0.75 to 2.0 from `Prefs.rates`, plus 2.5 and 3.0) and a slider in 0.05 steps. The speed is remembered per book, with the default from Settings for new books.
- Sleep sheet: 15, 30, 45, 60 minutes, end of chapter, custom, and Cancel when active. Remaining time shows on the button. Uses `startSleep`, `startSleepEndOfChapter`, `cancelSleep` and the existing fade.
- Bookmark: one tap adds a server bookmark at the position (`addBookmark()`), with a snackbar offering Rename. The list is the second tab of the chapters sheet.
- Read Along button appears here when the word map is ready, as on desktop.
- Gestures: swipe down closes; double tap on the left or right half of the cover skips back or forward. No other hidden gestures.

**As built (milestone A4, M3).** Files: `qml/mobile/NowPlayingSheet.qml`, `SpeedSheet.qml`, `SleepSheet.qml`, `ChapterSheet.qml`, `NpChip.qml` (48 dp choice chip); shared with the desktop: `components/ChapterList.qml`, `BookmarkList.qml` (extracted from `NowPlayingView`, same look and behaviour, plus a `touch` mode), and `Scrubber`, `GlyphButton`, `TransportControls` with a `touch` property (default `Theme.isMobile`; the desktop render is pixel-identical).

- `NowPlayingSheet` takes `player`, `prefs`, `reader`, `library`, `downloads`, `session`, `win` and emits `closeRequested()` and `readAlongRequested()`. Sub sheets go through `win.openSheet(component, props)` and the snackbar through `win.showSnackbar(text, action, callback)`; without a shell (tests, renders) the sheet uses a small local host and snackbar.
- Layout: a column of at most 480 dp under 840 dp (the cover takes the leftover height and stays square, minimum 96 dp); from 840 dp two columns, with `ChapterSheet` embedded on the right and its tabs switching in place.
- Scrubber: chapter scale (`chapterScale`), 48 dp tall, thumb 20 dp (26 while dragging), time bubble above the thumb with the chapter-relative time, elapsed and remaining under the track. The player is seeked once, when the finger lifts. `Accessible.onIncreaseAction` / `onDecreaseAction` skip forward and back by the configured seconds.
- Transport: previous chapter, skip back (shows the configured seconds), play/pause 72 dp, skip forward, next chapter; all at least 48 dp, pressed disc instead of hover, no tooltips on touch.
- Double tap on the cover is timed with the wall clock (350 ms, same area), because `TapHandler.tapCount` follows event timestamps; a "+30 s" mark flashes on the tapped half. Swipe down works from the handle row and the cover only, so the scrubber and the lists keep their own drags; the handle row also has a close button.
- Speed: `Prefs.rates` plus `Prefs.extraRates` (2.5, 3.0), a 0.5 to 3.0 slider in 0.05 steps, "Reset to default". The speed is stored per book in `Prefs.bookRates` (`rateFor` / `setRateFor`); the sheet re-applies it when the loaded book changes while it is alive.
- Sleep: 15, 30, 45, 60 minutes, end of chapter, custom (1 to 600 minutes), Cancel while a timer runs; the button shows the time left.
- Bookmark: one tap calls `addBookmark()` and shows "Bookmark added at m:ss" with Rename, which opens the Bookmarks tab with the new row in edit mode. Rows have a visible "more" button (go to, rename, delete); long press opens the same menu.
- Not available from the player API: whether a running sleep timer is "end of chapter" (the sheet remembers what it started itself), and a per-book speed (kept in `Prefs`, so it is per device).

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
Core thread (C++, in the service process)  Android main thread (Java, same process)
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

- `PlaybackService` (Java) extends `MediaLibraryService`, declared `exported="true"` with both intent filters (`androidx.media3.session.MediaLibraryService` and `android.media.browse.MediaBrowserService`), `foregroundServiceType="mediaPlayback"` and the `FOREGROUND_SERVICE` and `FOREGROUND_SERVICE_MEDIA_PLAYBACK` permissions. It lives in the `:core` process (see 5.9 "As built"; the A0 spike showed the service and the core must share one process, and the Activity must not) and hosts the headless C++ core (section 15). Whether the service can instead share the Activity's process and Qt instance is spike question 7; the diagram below holds either way, the arrow between UI and core is just IPC or a function call.
- `ExoPlayer` holds the book's files as a playlist. `IAudioOutput::setSource(url, startMs)` becomes "make this item current at this position"; `preload(url)` becomes "append this item", which gives a real gapless transition instead of the two-player swap. `finished()` is emitted only when the playlist has no next item prepared, which is what `PlayerController::onOutputFinished` expects.
- `BookPlayer` (Java, a `SimpleBasePlayer`) is what the `MediaSession` wraps. It is not ExoPlayer. It presents the current chapter as the timeline (duration is the chapter length, position is the position inside the chapter), with the chapter title as title, the author as artist and the book title as album. Its command handlers do not touch ExoPlayer; they forward to C++ as the `IPlatformMediaSession` signals (`playRequested`, `pauseRequested`, `seekRequested`, `seekByRequested`, `nextRequested`, `previousRequested`). `PlayerController` then acts through `IAudioOutput` as usual. One brain, one path.
- `AndroidMediaSession` (C++) implements `IPlatformMediaSession`: `updateMetadata`, `updatePlayback`, `updatePosition` push state into `BookPlayer`. Cover art comes from `CoverCache` as a file, never a tokenised URL (`MediaSessionBridge::isSafeArtUrl` already enforces this).
- In the headless design `PlayerController` and the rest of the core run in the service process; the UI process holds proxy objects only (section 15). The `Media3AudioOutput` and `AndroidMediaSession` code above is unchanged by that.
- Threading: ExoPlayer is used from the Android main thread only. C++ to Java calls post to the main looper; Java to C++ callbacks are delivered with `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` onto the Qt thread. No shared mutable state.
- Position updates: Java reports the position every 250 ms while a UI client is connected and visible and every 1,000 ms otherwise.
- `BookPlayer` presents the book's chapters as the playlist (one window per chapter, current chapter's duration and position), so the car's queue view and Now Playing icon work (section 16.5). Next and previous map to seconds or chapters per the Settings option.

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

In the headless design the sync, sleep timer and chapter tracking run in a service process that has no window, so the suspend rule that matters is the Activity's, not the core's. A service-hosted Qt instance has no `ApplicationSuspended` for the UI to trip over, which removes risk R1 for the core. Whether that holds is spike questions 2 and 7. The UI process still sets `android.app.background_running` to `true` if it keeps any timers (the reader's Read Along follow), and `MobileWindow` stops animations when `Qt.application.state` is not active.

While playing, the service holds the wake lock through ExoPlayer, so the Qt thread keeps running with the screen off. While paused there is no wake lock and no foreground service after a few minutes; every pause therefore syncs immediately (it already does) and writes the pending store first.

### 5.5 Foreground service lifecycle

Follow Android's rules for the hardening change, which Media3 mostly does for us:

- The service starts when the user presses play in the app (activity visible), so it has while-in-use capability.
- It stays in the foreground through transient interruptions and buffering.
- On pause it leaves the foreground after Media3's default delay, keeping the notification so play still works from it. A play from the notification, a headset button or the lock screen is an explicit user action and may restart it.
- Playback resumption after a reboot or process death (`onPlaybackResumption`) is on: a media button press, or the car asking to resume, restores the last book and position from the pending store without any Activity. It never autoplays on its own (section 16.7).
- Target API 36 for v1 (Play's requirement for new apps since 2026-08-31). API 37 adds the while-in-use requirement for background audio; the design already meets it, so moving up is a manifest change plus a test pass with `adb shell cmd audio set-enable-hardening throw`.

### 5.6 Process model, swipe-away and Android Auto

Decided: the service is headless from the start. The playback service process owns the player, the queue (chapters), the sync and sleep timers, the pending store and the Audiobookshelf session. The Activity and the Qt UI are optional clients.

- Swipe-away: the Activity is destroyed, the service and its foreground notification stay, playback continues, syncs continue. Stopping is done from the notification, the lock screen, the car, a headset or by opening the app. This replaces the earlier "swipe-away means stop" design and its `onTaskRemoved` hack.
- Cold start by Android Auto, a headset button or the assistant: the system binds `PlaybackService`. Java answers browse requests at once from the disk snapshot while the Qt core boots behind it (section 16.3); a play request waits for the core, typically a second or two.
- The UI reconnects to the live core when the app is opened, shows the current book and position at once, and can close again without affecting playback.
- Full design, the options considered and the cost are in section 15; the Android Auto details are section 16.

### 5.7 Headset, Bluetooth and car buttons

- Play/pause: toggles.
- Next and previous: by default skip forward and back by the configured seconds, because audiobook chapters are long and a mis-press that jumps a chapter is costly. Setting switches them to chapter navigation.
- Notification and lock screen: skip back, play/pause, skip forward in the compact view; previous and next chapter added in the expanded view. Seek bar shows the chapter.
- Volume keys: system media volume (the activity sets the media stream as its volume control stream).

### 5.8 Formats

ABS direct-play files (mp3, m4b/m4a AAC, opus, flac, ogg) are within ExoPlayer's default extractors. `forceDirectPlay: true` is already sent, so HLS is not expected. Formats ExoPlayer cannot decode on a given phone (rare: some ALAC or WMA files) fail with a clear error in v1; asking the server to transcode is a later option. Chapters come from the server, not the container, so m4b chapters do not depend on the decoder.

### 5.9 As built (A2, Media3 side)

Written 2026-12-18. Code: `packaging/android/` (manifest, gradle, Java in `src/org/oriel/`, resources) and `src/audio/platform/android/` (C++). Verified on a Samsung S26 Ultra (Android 17, screen off and locked throughout) with the throwaway harness `tools/android-harness/a2-harness/`; the real app target was not run with this code yet (it needs the core host from the other A2 pieces).

- **Process and manifest.** `PlaybackService` and the Qt core service (`org.oriel.core.CoreService`, written by the core-host work) both run in `:core`; the Activity is in the main process. Application id is `org.oriel.client` for now (`QT_ANDROID_PACKAGE_NAME` in the top-level CMake `if(ANDROID)` block); Java looks resources up by name, so changing it needs no code change. `network_security_config.xml` allows cleartext, because ExoPlayer's HTTP stack enforces that policy (Qt sockets do not) and most Audiobookshelf servers are plain http on a LAN; this wants a per-host setting with the sign-in work.
- **Where the pieces are.** `PlayerBridge` (ExoPlayer, one playlist, `setSource` adopts an already queued file without a gap, `preload` appends) is driven by `Media3AudioOutput` through static JNI calls that post to the main looper. `BookPlayer` (a `SimpleBasePlayer`) shows the book's chapters as the queue (50 either side of the current one), the current chapter as timeline, and forwards every command to C++; `AndroidMediaSession` pushes metadata, state and position into it through `SessionBridge` and a `SessionModel` that outlives the service. Java to C++ goes through one `Relay` object whose signals are connected with `Qt::QueuedConnection`; there is no other shared state. Natives are registered by `QJniEnvironment::registerNativeMethods` the first time the factories run (no `JNI_OnLoad`), which also hands the Android context to Java and marks the native side ready; commands that arrive earlier are dropped, except one pending `play`.
- **Token out of the url.** The core's stream urls carry `?token=`. `PlayerBridge` splits the token off (`UrlAuth`) and sends it as `Authorization: Bearer`; the playlist item id and uri never contain it. Seen on the wire in the harness: the request path had no token and the header was present.
- **Audiobook EQ.** `PlayerBridge` builds its ExoPlayer with `EqRenderersFactory`, whose `DefaultAudioSink` carries `EqAudioProcessor` (Media3 `AudioProcessor`, runs before the speed stage; audio offload stays off). The core pushes the selected preset through `Media3AudioOutput::setEqProfile` and `PlayerBridge.setEq`; a change applies live with a 20 ms crossfade. Android Auto and the notification reach the same player, so the car hears it too. Details, numbers and what is unverified: [docs/eq.md](../eq.md).
- **Finished and gapless.** `finished()` is emitted when ExoPlayer moves to the preloaded next file by itself (the controller then calls `setSource(next)`, which finds it is already current and does nothing) and when it reaches the end of the last queued file. Crossing a file boundary during playback showed no buffering and a continuous position.
- **Interruptions.** Transient focus loss shows as `bufferingChanged(true)` then `false`; permanent focus loss and headphones unplugged become `pauseRequested` through the session (ExoPlayer set play-when-ready false, `PlayerController` then pauses and syncs). `IAudioOutput` needed no new signal. Observed with a second client taking focus (`GAIN_TRANSIENT` and `GAIN`); headphone unplug itself was not tried.
- **Foreground, the A0 finding explained.** Media3 only drives its notification and foreground promotion for sessions registered with the service, and it registers a session when the first controller binds. A service started with `startForegroundService` and no controller therefore never promoted. `PlaybackService.onCreate` calls `addSession(session)` itself (checked by removing it: no `onUpdateNotification` call, placeholder notification stays). On top of that `onStartCommand` always calls `startForeground` at once (reusing the Media3 notification if it is showing, else a placeholder with the same id) so the five second rule holds on every start path, and a started service with no book loaded stops itself after 15 s. Cold `am start-foreground-service` of the playback service alone: foreground within 2 s, stopped after 15 s. Playing: MediaStyle notification with chapter title, author and three actions.
- **Controllers.** A `MediaController` bound to the service (what Android Auto and the system UI use) sees the chapter queue, chapter duration and position, title, artist, album and the next/previous commands; `seekTo(item, ms)` arrives in C++ as `seekRequested(absolute seconds)`; `cmd media_session dispatch` play, pause, play-pause, next, previous, fast-forward and rewind arrive as the matching requests and the new state returns to the notification and the platform session.
- **Position reports.** 1 s by default, 250 ms after `setUiClientVisible(true)` (counted: 5 and 20 reports per 5 s). ExoPlayer reports only in `READY` or `BUFFERING`, so a source change never sends a transient 0.
- **Not done in A2.** `LibraryCallback` answers an empty root (A3). Artwork is only taken from a local file path and shown in the notification; not exercised on a device (the harness has no cover). Speed from the notification, custom actions and the sleep timer button are A3. Unplugging headphones, a real phone call and Bluetooth buttons were not tried. `CoverProvider` does not exist yet. The Qt Multimedia based `QtAudioOutput` is still compiled in on Android; whoever builds `OrielCore` for Android passes `abp::android::createMedia3AudioOutput` as `Options::output`.

## 6. Storage and downloads

- Location: `QStandardPaths::AppDataLocation` (app-private internal storage). No storage permission, encrypted at rest with the device, removed on uninstall. `DownloadManager::defaultRootDir()` already resolves this. SD card is later.
- Engine: `DownloadManager` unchanged (Range resume, `.part` files, size check, index). It dies with the process and already resumes on the next start.
- Keeping it alive: `DownloadService`, a small Java foreground service of type `dataSync` with a progress notification, started when a download is enqueued while the app is visible and stopped when the queue is empty. It does no I/O itself; it keeps the process in the foreground so the C++ manager keeps running. In the headless design `DownloadManager` runs in the service process, which is already foreground while playing; the separate `dataSync` service is still needed when downloads run with nothing playing. Android 15 limits `dataSync` services to about 6 hours per 24 hours for apps targeting 35 or higher (from memory); when the system times it out the downloads pause and resume on the next launch. User-initiated data transfer jobs are the long-term replacement.
- Notification permission (Android 13+): requested the first time a download starts, with one sentence of explanation. Media-session notifications do not need it (from memory; confirm in A2).
- Network: Wi-Fi only by default, using `QNetworkInformation::isMetered()`; a per-download "Download now on mobile data" override.
- Space: existing free-space check with `setMinFreeBytes`; raise the floor to 500 MB on phones and show the reason.
- Cover cache: all covers on mobile go through `CoverCache` (header auth), which closes the "covers load with the token in the URL" gap for this platform.
- Backup: `android:allowBackup="false"` in v1. Downloads are large and the token blob cannot be restored anyway (section 7).
- A book downloaded but never played online currently starts offline as one chapter. Fix in A4: the download plan stores `chapters.json` at download time (`OfflineBackend::saveChapters` already has the format).

### 6.1 As built (A5, 2026-12-18)

Decisions and what changed against the plan above:

- **Service model.** The core process (`:core`) owns downloads; `DownloadManager` runs in it, headless. `org.oriel.DownloadService` is a plain Java `Service` of type `dataSync` (`FOREGROUND_SERVICE_DATA_SYNC`) in `:core`. It does no I/O. The C++ `DownloadNotifier` (`src/app/android/download_notifier.*`) pushes `{active, title, percent, waitingWifi, waitingNet}` over JNI at most once a second and only when it changed; `active > 0` starts and updates the foreground notification, `0` stops the service. The service stays up while anything is queued, downloading, backing off or waiting for Wi-Fi (so the process keeps its priority when the network returns). Simplest robust option because it needs no Work library, keeps the existing C++ engine and resumes by itself; a WorkManager or user-initiated data transfer job would copy files in Java for no gain. Android 15's six hours per day limit: `onTimeout` stops the service, the resume job continues later.
- **Starting from the background.** `startForegroundService` is refused when the app has no foreground state (measured on the S26 Ultra, Android 17: `ForegroundServiceStartNotAllowedException` when the core was woken from adb with the phone locked). From the UI (a tap on Download) it is allowed. A background wake-up uses `DownloadResumeJob` (job id 4712, persisted, `RECEIVE_BOOT_COMPLETED` only for that, network type unmetered while Wi-Fi only is on, else any): the system lets a running job start a foreground service, and the job starts the core (`CoreHost.ensureStarted`) and the service, then holds until `downloads/index.json` has no queued or downloading book (10 minutes at most, then it asks to be rescheduled). Scheduled when work appears, cancelled when it is gone, never rescheduled while pending (that would cancel a running job). No boot receiver: the persisted job is the boot hook (Android 15 forbids starting `dataSync` from `BOOT_COMPLETED` anyway). Without the foreground service Doze blocks the core's network (`blockedReasons=2` seen on the phone), which is why the service matters even though the process stays alive.
- **Notification.** Channel `downloads` (low), ongoing, progress bar, actions Pause (all active books go to Paused) and Cancel (queued and downloading books are deleted; finished ones stay). A finished or failed book posts one normal notification on channel `download_results`. Denied `POST_NOTIFICATIONS` (asked once at first run): the foreground service still runs (the system lists it in its task manager), only the shade entry is missing; nothing throws.
- **Wi-Fi only.** Unchanged policy (`setHold`); the real `ConnectivityManager.isActiveNetworkMetered()` JNI path was run on the phone and reads unmetered on Wi-Fi. Metered could not be produced without changing the phone's Wi-Fi settings, so the hold was exercised with the dev command's fake monitor (`dlmetered on`: notification and `waitingForWifi`, release by `off`). Not done: the per-download "download now on mobile data" override.
- **Network loss and resume.** A connection-level error (refused, closed, timeout, no host) or 429/502/503/504 no longer fails a book: it goes back to Queued with its `.part` file, reason "Connection lost, retrying (...)", retried after 2, 4, 8 ... 60 s with an HTTP Range; any received byte resets the streak. After 15 minutes without data the book is "stalled" (Queued, "Waiting for the network", no timer) until `retryNow()` (a metered-state change, the Wi-Fi hold released, `resume`, the job waking a fresh core). 404, 401/403, corrupt or oversized files, disk errors still fail at once with Retry. A restart, a killed process or an update resumes from the `.part` size. A source that is not `ready()` (the core has not restored the sign-in yet) starts nothing and requests no plan until it is: after the first device restart the resumed download hit `401` and failed for good before this was added.
- **Storage.** App-private internal storage (`filesDir/downloads`), as planned: no permission, removed on uninstall. Free and total bytes come from `statvfs` (`storage_info.cpp`; QStorageInfo walks the mount table), checked against the plan before the first request with a floor of 500 MB (`CoreOptions::minFreeBytes`, Android only) and the message "Not enough storage: this needs X (including Y kept free), the device has Z free". Cache limit: the existing cover cache limit setting.
- **Offline content.** The plan stores `chapters.json` at download time (`DownloadPlan::chapters`, written next to the audio; `DownloadManager::offlineSession` returns them, so a never-streamed book opens with its chapters and the car's chapter list works offline). Covers are downloaded with the book and served from it; ebooks use the key `ebook:<itemId>` (one epub) as before.
- **UI.** `DownloadsPage`: the `error` role is shown on failed and backing-off rows, a Paused state with Resume, Cancel for paused books. IPC: `downloads.pause`, `resume`, `pauseAll`, `retryFailed`.
- **Car.** `OrielCore` rewrites `browse.json` (two seconds after any download change) with the Downloads tab built from finished downloads; `LibraryCallback`'s file observer notifies the open lists (A3). Test: `snapshotFollowsDownloadsCompleteAndRemove`.
- **Verified on the S26 Ultra (debug build with dev commands, Wi-Fi, 2026-12-18):** a 159 MB book downloaded in about nine seconds with chapters stored; opened with the server unreachable (`offline on`) with 39 chapters and seeked; its position uploaded after going back online (server row checked, then deleted: it did not exist before). Network loss with `set-package-networking-enabled false`: state Queued with the reason and the notification reads "waiting for the network"; recovery resumed with a Range after the network came back, once the foreground service held the process (before it, Doze blocked the retry). Pause and resume through the core, Wi-Fi hold with the notification, persisted resume job present in `dumpsys jobscheduler`, process restart (reinstall) resumed the partial file. Free and total bytes matched `df`.
- **Not verified on a device:** tapping the notification's Pause and Cancel buttons (not reachable from adb), a real mobile-data switch, a reboot, Android 15's time limit, the Android Auto Downloads tab with a head unit, and listening to offline audio (Android 17 audio hardening silences background starts from adb).

## 7. Sign-in and token storage

- `AndroidTokenStore : ITokenStore` calls `TokenVault` (Java): an AES-GCM key generated in the Android Keystore (non-exportable), ciphertext and IV in app-private `SharedPreferences`. Read, write, remove, keyed by the same account string as desktop (`<user>@<serverUrl>`, and `bookbridge:<user>` for the BookBridge password).
- Why not QtKeychain: it would have to be cross-built per ABI and audited for what it does on Android, for 120 lines of benefit. `ITokenStore` exists precisely so the store can be swapped. Jetpack's `EncryptedSharedPreferences` is deprecated and is not used.
- A Keystore key does not survive a restore to another device or some lock-screen changes. A decrypt failure is treated as "signed out", not as an error loop.
- The token never appears in a URL on Android (section 5.1 and 6), in logs, or in the media session.
- Plain http: allowed, with the warning in 4.1. The manifest must set `android:usesCleartextTraffic="true"`: Qt's own sockets are not subject to the platform's cleartext policy (assumption, same as the macOS note in `docs/build-macos.md`), but ExoPlayer's HTTP stack is, and a LAN `http://` server is the common self-hosted case.
- HTTPS: Qt for Android does not ship OpenSSL. The APK must include `libssl_3.so` and `libcrypto_3.so` through `QT_ANDROID_EXTRA_LIBS` (Qt's "Adding OpenSSL Support for Android" page), or every https request fails with "TLS initialization failed". This is the first thing A0 checks.
- Private certificate authorities: common in homelabs. Add a network security config that trusts user-installed CAs so ExoPlayer accepts them; whether Qt's TLS backend reads user CAs on Android is unknown (spike question 6). Self-signed certificates without a CA stay unsupported, as on desktop.
- Server auth changes (checked live 2026-12-18, A1a): the test server is Audiobookshelf 2.39.0. It has `POST /auth/refresh` (answers 401 `Invalid refresh token` to a bad `x-refresh-token`), and it still accepts the legacy long-lived JWT (no `exp`, no `type`) that the test setup uses. A refresh token comes from `POST /login` with the header `x-return-tokens: true`, which needs a password, so the success path of the refresh flow is NOT verified live (only the mock server covers it). Implemented: `AbsClient` sends that header on login and keeps `accessToken` and `refreshToken`; a 401 on an authenticated request triggers one `POST /auth/refresh` (shared by requests that fail together) and one retry; `Session` stores the refresh token under `<account>#refresh` and the new access token after each refresh. No refresh token (legacy token, API key): a 401 goes straight to `requestFailed(authFailed)`, nothing speculative.

### As built in A2 (2026-12-18)

- Storage: `TokenVault.java` (`packaging/android/src/org/oriel/core/`). One AES-256-GCM key in the Android Keystore (alias `oriel.token.v1`, non-exportable, no user-auth requirement), one file per entry in `<filesDir>/oriel-vault/`: `version | ivLength | iv | ciphertext`. **Deviation from the text above:** files, not `SharedPreferences`. `SharedPreferences` is not safe across the two processes of the app (the UI process would read a stale cache), and a file per entry replaced by an atomic rename is. The file name is the SHA-256 of the account (user and server URL are not listed in the directory), and the account is the GCM associated data, so an entry copied onto another account's file fails to decrypt.
- Entries are keyed exactly as on desktop: `<user>@<serverUrl>` for the access token, `<user>@<serverUrl>#refresh` for the refresh token (`Session` writes both). Updating the app keeps the key and the files. Backup is off, so nothing is restored to another device; if the key is lost anyway, or a file is corrupt, the entry is deleted and reads as "missing" (signed out, one log line, no error loop). `TokenVault` never logs a token or an account and never throws to native code.
- C++: `abp::VaultTokenStore` (`src/api/platform/android/token_store_android.*`) implements `ITokenStore` over a blocking `IVault`; `abp::android::createAndroidTokenStore(parent)` wires it to `TokenVault` through JNI. The Android branch of `KeychainTokenStore` now forwards to it, so `Session`, the reader and every default-constructed store use the Keystore, in either process. The in-memory A0 stand-in is gone.
- Tests: the store contract (round trip, `#refresh` entry, missing reads as empty without an error, real failures surfaced, `Session` writing both tokens and no token on disk) runs on a desktop against a fake vault (`tests/app/tst_core_host.cpp`). The Keystore side is tested on a device by `TokenVaultSelfTest` (13 checks: unicode round trip, no plaintext in the file, fresh IV per write, entry bound to its account, corrupt file, key lost, write after key loss), run by `tools/android-harness/a2-harness/core/run-tests.sh`. Measured on the Samsung S26 Ultra (Android 17): all pass; a token seeded into the vault is read back by the core after a process restart and signs in against the live server; a plaintext search of the app's private storage for the token finds nothing.

## 8. Sync correctness

This is where a phone differs most from a desktop: it is offline often, paused for hours, and competes with other devices. All of it is shared C++ and testable on desktop.

### What exists

- Online: `POST /api/session/{id}/sync` every 15 s and on pause, seek and close, with `timeListened` as wall-clock seconds not scaled by rate. Unsent listened time is carried into the next sync.
- Ebook: `EbookPendingStore` writes each position to disk first, uploads when the server accepts, and skips the upload when the server's `lastUpdate` is newer and its location differs.
- Offline audio (before A1a): `OfflineBackend` kept the position in `QSettings` and never uploaded it; an expired session (404) was not reopened. A1a replaced both (see "Implemented in A1a" below).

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

- Position: `PATCH /api/me/progress/{id}` with `currentTime`, `progress` and `duration`, the endpoint already used for ebooks (verified live 2026-12-18 for the ebook fields and the audio fields, on a throwaway item). The server does not derive `progress` from `currentTime`: a PATCH without `progress` leaves the old value, so `progress` (and `duration`) are always sent. A PATCH on an item with no progress row creates it.
- Listening time: Audiobookshelf has a local-session sync endpoint that the official mobile app uses to deliver offline sessions with their `timeListened` `POST /api/session/local` (VERIFIED LIVE 2026-12-18). The body takes a client-chosen `id`, `libraryItemId`, `mediaType`, `duration`, `currentTime`, `timeListening`, `startedAt`, `updatedAt`, `startTime`, `displayTitle`, `playMethod: 3` and `deviceInfo`; the reply is plain `OK`. It stores the session (visible in `/api/me/listening-sessions`) and moves the progress row to `currentTime`. Posting the same `id` again does not add the time again (the server holds the cumulative `timeListening` for that id), so a retried upload is safe. Quirk: afterwards the row's `lastUpdate` was five hours in the past (the server's time zone), so Oriel follows every local-session upload with the position PATCH, which stamps `lastUpdate` correctly. Offline sessions are uploaded through it.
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

### Implemented in A1a (2026-12-18)

- `src/api/audio_pending.*`: `AudioPendingStore`, the durable queue (`audio-positions.json` next to the downloads), one entry per book with position, baseline, offline session (stable id, cumulative listened seconds) and the 7-day alternate. `AudioPendingStore::resolve` is the rule above as a pure function.
- `src/api/audio_sync.*`: `AudioPositionSync` uploads the queue on sign-in, on every `progressReady`, every 60 s, and before a book starts (`OfflineBackend::startSession` settles a waiting position first so `/play` returns the merged value). Signals: `conflictResolved(book, localWon, used, other, otherAt, significant)` (the data for the one-line notice; the UI is not built yet), `positionAdopted`.
- `OfflineBackend`: offline sessions write to the queue instead of `QSettings` (the old key is still read for a position written before). Online syncs that fail (offline, 401, session gone) record the position; accepted syncs keep the baseline current. Only the single-writer core creates the sync object.
- Rule decisions made where this section was ambiguous: (a) a dirty entry whose position equals the baseline (only listening time queued) never overwrites the server position; (b) when both moved and the server gives no `lastUpdate`, the further position wins; (c) an upload after a reopened session (404) sends our position, because the player is actively playing and is the latest mover; (d) the ebook rule has the same shape: `EbookPendingStore::decide`, baseline `baseCfi` captured from the server's value just before the first local save (`AbsClient::ebookBaseline`) and advanced by `markSynced`. Entries written before A1a have no baseline and fall back to the time comparison with skew correction.
- Clock skew: `AbsClient::skewMs()` from the `Date` header of every reply (smoothed). Found while testing: Qt's RFC 2822 parser rejects the `GMT` suffix, so the header is parsed with a fixed format. Checked live: skew about -100 to -700 ms on the test server.
- Session lifetime: a 404 on sync or close reopens a session with `/play` for the same book, remembers old id -> new id inside `AbsClient` (the player keeps its id), carries the listened time over and repeats the request once. A second 404 does not loop. 401/403 never reopens, never stops playback; the position goes to the queue. Verified live: a session closed behind the client's back answers 404 on sync (`Not Found`), and the reopen delivers.
- Not done in A1a: the "Resumed from the server..." UI line and the "Signed out by the server" prompt (QML), the 15 s/60 s/120 s cadence split by network type, `syncIntervalMs` at run time.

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

### 9.1 As built (A6)

Files: `qml/components/ReaderStage.qml` (the page: image, taps, drags, wheel, long press; shared with the desktop `ReaderView`, which uses it with `touch: false` and is unchanged), `qml/mobile/ReaderPage.qml` and the sheets `ReaderContentsSheet`, `ReaderResultsSheet`, `ReaderSettingsSheet`, `ReaderListenSheet`, `ReaderNoteSheet`, `ReaderFootnoteSheet`. `MobileWindow` has `openReader(followAudio)`, `closeReader()`, `readerOpen`, and a `Loader` for the page above the tabs and below the sheets; Back goes: top sheet, then the reader (selection, search, link history, then the reader itself), then the tab stack. Now Playing's Read Along calls `openReader(true)`, which opens the reader and jumps to the audio position; BookPage and BookSheet call `openReader()` after `reader.openEbookItem`. The reader object stays in the UI process (`RemoteAppContext` wires it to the replicated player), so no new IPC was needed; the transport bar calls `player.togglePlay()` and `player.skip()` on the proxy, and "Play from here" is `reader.playFromHere()` (seek) plus `player.play()`.

Decisions:

- **Touch tap has no 220 ms wait.** The wait exists to tell a click from the first half of a double or triple click. On touch, long press selects a word and there is no double tap, so a tap acts at once: link or highlight, else the zone (left third back, right third forward, centre toggles chrome). The desktop keeps its wait and left-30% rule. Taps beside a tablet's text column (capped at 640 dp) count for the zones too.
- **The chrome overlays the page.** The page never resizes when the chrome comes or goes, because that would re-paginate on every centre tap. The page keeps a one-line footer (chapter and page, or the gap note) when the chrome is hidden. The chrome hides itself after 4 s without a touch, not while a sheet or the search bar is open or a selection is on.
- **Selection:** long press selects a word (`selectWordAt`); keeping the finger down and dragging grows it (`extendSelection`); the bar offers Copy, Sentence, Highlight and Note. There are no draggable handles: the controller exposes only the bounding rectangle of the selection, not the two ends. A tap clears a selection.
- **Settings** (Aa sheet): size (A- / A+, 8 to 40 pt), typeface, theme (Auto, Light, Sepia, Dark), line spacing (new `ReaderController.lineHeight`, 110 to 200 %, 135 default), margins (narrow, normal, wide; a page property, not a controller one), "tap anywhere to go forward", keep screen on. Size, typeface, theme and line spacing are the controller's own persisted settings (`reader/*` in QSettings, shared with the desktop reader); margins, tap-forward and keep-screen-on are `Prefs` (`readerMargin`, `readerTapForward`, `readerKeepScreenOn`). The Settings page rows (Font size, Typeface, Reader theme, Keep screen on) edit the same values. Brightness is the system's.
- **Keep screen on:** `platform.setKeepScreenOn(bool)` (`PlatformServices`; Android: `FLAG_KEEP_SCREEN_ON` through JNI on the UI thread, desktop: remembers the value). The page asks for it while `prefs.readerKeepScreenOn` and (Read Along is following a playing audiobook or Listen is speaking), and drops it when that stops or the reader closes.
- **TalkBack:** the stage's accessible name is "Page x of y." followed by the page text (`ReaderController.pageText`, the slice of the chapter text on the page), so a screen reader can read the page although it is an image.
- **Sheets:** footnotes, the external-link question (`ConfirmSheet`), the note for a highlight, saved highlights (tap one: edit or remove), contents with three tabs, search results, Listen.
- **Rotation:** the stage is the viewport; a size change goes through `setViewport` and the controller's 80 ms debounced `relayout()`, which keeps the first character of the page (or the audio position while following).
- **Performance:** `relayout()` rebuilds the chapter document and repaginates synchronously on the UI thread, once per size or font change (debounced). It was not moved to a worker: `QTextDocument` layout of a chapter is a few tens of ms on the desktop for the test books, and nothing measured on a phone yet. Measure with a real book on the S26 before deciding.
- **Not done:** hiding the system bars (immersive mode; the page sits between the status and gesture bars and the chrome draws under the status bar), selection handles, pinch to zoom (deliberately omitted), a "Following the audio" label (the transport bar and the Jump button carry that).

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
14. Swipe the app away while playing: playback continues and syncs; reopen the app and the UI shows the live position; stop from the notification and check the position on the server.
15. Phone with aggressive battery management (if one is available): does playback survive 30 minutes.
16. Reader: page turns by tap and swipe, font sizes, dark and sepia, rotation, search, highlight, footnote, external link.
17. Read Along: highlight keeps up by ear for 10 minutes, including one gap.
18. Listen (TTS): speaks, turns pages, pause and resume.
19. TalkBack: complete sign-in, start a book, change speed, set a sleep timer, turn a page.
20. Font scale 200%, dark mode, split screen, a tablet if available.

## 13. Risks

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R1 | A headless Qt instance in a service process does not start or stay alive reliably without an Activity (no precedent found for a Qt Quick app's core in a `QtService`) | Medium | High | Spike questions 1, 2 and 7 in A0 are the gate; fallback is option K (Java port of the core, section 15), about 8 to 12 days more |
| R2 | Swipe-away or process death between syncs loses listened time | Low | Medium | Pending store is written before every sync, so the position is never lost, only delayed; the service keeps running after swipe-away |
| R3 | JNI bridge bugs: threading, lifetime after activity recreation, double sessions | Medium | High | One-directional queues, no shared state, contract test on device, "Don't keep activities" in the emulator script |
| R4 | OEM battery managers kill the foreground service | Medium | Medium | Correct service type and notification; Battery help page; nothing more is possible from an app |
| R5 | Server auth model changed (refresh tokens) and long-lived phone sessions break | Medium | High | A1a: server 2.39.0 has `/auth/refresh` and still takes the legacy token; refresh implemented, success path verified against the mock only (needs a password login to get a refresh token); 401 keeps playing and queues positions |
| R6 | Offline upload endpoints behave differently from memory | Medium | Medium | A1a verified PATCH (audio fields) and `POST /api/session/local` live 2026-12-18; both work as designed (quirks in section 8) |
| R7 | Phone UI drifts into a generic look, or cannot be judged without a device | Medium | Medium | `Basic` style and own `Theme` only; mock renders reviewed at each milestone; device screenshots from the maintainer |
| R8 | TLS on Android: missing OpenSSL, private CAs | High at first | Medium | First check in A0; documented in the build guide |
| R9 | Play closed-test rule and developer verification delay release | Medium | Low | Direct APK first |
| R10 | Qt upgrade breaks the copied Gradle template or NDK pin | Low | Low | Pin Qt per release; refresh step documented |
| R11 | Reader rendering too slow or memory-heavy on mid-range phones | Low | Medium | Measure in A5; pre-render one page only; worker thread for parsing |
| R12 | Desktop work keeps changing `PlayerController` and `AppWindow` under the mobile branch | Medium | Medium | A1 lands the shared changes on master first; mobile QML lives in its own directory |
| R13 | IPC between the UI client and the core is a new surface: state drift, reconnection after process death, two writers | Medium | High | Single-writer rule (the service writes audio progress, the UI only asks); one versioned protocol with a contract test; UI treats the core as remote even on desktop mock runs |
| R14 | Car cold-start budget (10 s to launch and to load content, 2 s for buttons) missed because Qt boots slowly | Medium | Medium | Browse answered from a Java-readable snapshot; core boots in parallel; measure on a mid-range phone in A3 |
| R15 | Play's car review rejects or delays the app, and Play holds all updates until approved | Medium | High | Run the quality checklist (section 16.9) on the DHU first; use the internal test track, never the production listing, to prototype; keep the APK channel independent |
| R16 | Android Auto behaviour differs from the docs (limits on items, custom action count, artwork loading) | Medium | Medium | Verify the items in section 16.11 on the DHU and in a real car early in A3 |
| R17 | Two Qt instances (UI and core) cost memory and battery on low-end phones | Medium | Low | Core is `QCoreApplication` without QML; UI process can exit freely; measure in A2 |

## 14. Milestones in detail

### A0. Toolchain and spike (4-6 days)

Install the kits, NDK and OpenSSL on the Linux build machine. Build the unchanged app (desktop compact shell, `QtAudioOutput`) to an APK just to prove the pipeline. Write a throwaway `PlaybackService` (a `MediaLibraryService` with ExoPlayer) with one JNI call each way, plus a second throwaway that boots a `QCoreApplication` in the service process. Answer:

1. What happens to the Activity's process when the task is swiped away while a foreground service is running? Does Qt end the process?
2. With the core in a service process, do timers and `QNetworkAccessManager` keep running for 30 minutes with the screen off?
3. Does `SystemPalette` with the `Basic` style follow Android light and dark, or does `Theme` need its own token sets?
4. Does the system font scale reach `Qt.application.font`?
5. APK size with and without Qt TextToSpeech and Qt Multimedia.
6. Does https work with the bundled OpenSSL, and are user-installed CAs trusted?
7. Can a Qt core start without any Activity (service started cold by `adb shell am startservice` and by a media button), how long does it take on the phone, and how much memory does a second Qt instance add? Can the service and the Activity share one process and one Qt instance, or must they be separate?
8. Which IPC works for the UI-to-core link on Android: Qt Remote Objects (does it build for Android in 6.12?), or `QLocalSocket` with a small JSON protocol?

Exit: the table at the top, with the answers recorded here. Decision gate: if 1, 2 or 7 fail badly, switch to option K (Java core) before A1 and re-cost A1 and A2.

### A1. Shared groundwork, sync fixes and headless-capable core (8-13 days)

Everything in "Changed in shared code" (section 2) and all of section 8, on master, with tests, verified against the live test server where the design depends on an endpoint. In addition: split `AppContext` into `OrielCore` and UI glue, persist the catalog, add `LibraryCatalog::search`, add the browse snapshot writer, define the single-writer rule (section 15). Desktop keeps working and benefits immediately: offline positions upload, expired sessions reopen.

**A1b landed (core split, catalog, search, snapshot), on branch `a1-core`:**

- `src/app/oriel_core.*` is `OrielCore`: client, session, catalog, player, downloads, offline backend, ebook pending store, cover cache, media session. No QML, no QtQuick/QtGui API; built as its own CMake target `oriel_core` and tested with `QTEST_GUILESS_MAIN` (`tests/app/tst_core.cpp`, `QT_QPA_PLATFORM=minimal`). `AppContext` is now the glue: it owns one `OrielCore`, adds `ReaderController` and the reader wiring, and publishes the same context properties, so `qml/` is unchanged. `AppOptions` is an alias of `CoreOptions`. The ebook position write on a page turn stays in the glue (the UI owns ebook positions, section 15.4).
- Single-writer rule, in code: `CoreOptions::writerMode = Enforce` takes `<data dir>/writer.lock`. The core that gets it is the writer: it alone uploads audio progress, hands out `authToken()`, writes `catalog.json` and `browse.json`, uploads pending ebook positions and publishes to the OS media session. A second core on the same dir is read-only: its player gets a guard backend that refuses `startSession` and drops sync and close, `authToken()` is empty, `mayWrite()` is false and nothing is written. Desktop uses `WriterMode::Always` (no lock, no change). Tests: `onlyOneCorePerDataDirIsTheWriter`.
- `LibraryCatalog::setPersistPath` loads and saves `catalog.json` (merged library, libraries list, current library; covers stored as a server-relative path, never the token; atomic replace; a corrupt or foreign file is ignored). `search(query, limit)` is `Q_INVOKABLE`; the ranking is in `src/api/catalog_search.*`.
- `src/api/browse_snapshot.*` and `docs/mobile/browse-snapshot.md`: the tree writer and reader.
- Open: `abp_audio` still links `Qt6::Multimedia` (so QtGui as a library) on desktop; the `ANDROID` branch of `src/audio/CMakeLists.txt` that drops it belongs with the audio changes. `OrielCore` itself uses no GUI API.

### A2. Headless playback service (16-24 days)

`PlaybackService`, `CoreHost`, `PlayerBridge`, `BookPlayer`, `Media3AudioOutput`, `AndroidMediaSession`, `AndroidTokenStore`, manifest and Gradle; the IPC protocol, `CoreClient` proxies and reconnection; `OrielActivity` as a client. UI is the existing desktop shell in its compact mode: ugly on a phone but complete, so audio can be used daily while the rest is built. Exit: device checklist items 1 to 11 and 14, plus: kill the UI process mid-book and reopen, reboot and resume from the lock screen. **This is the daily-usable point for the phone.**

### A3. Android Auto (7-11 days)

`LibraryCallback` (root hints, browse tree, search, `onSetMediaItems`, resumption), content styles and progress extras, `CoverProvider`, media button preferences and custom commands, error mapping, package validation, manifest and `automotive_app_desc.xml`, quality checklist, DHU and Media Controller Test runs, one real-car trip on an internal-track build. Exit: section 16.9 all green. **This is the usable-in-the-car point.**

### A4. Phone UI (11-17 days)

`qml/mobile/**`, the component adaptations, mock scenes and tests, safe areas, back handling, tablets by size class, all bound to the `CoreClient` proxies. Exit: all screens with real data, renders reviewed, TalkBack items of the checklist.

### A5. Downloads and offline (5-8 days)

`DownloadService`, notification permission flow, Wi-Fi only, storage bar, chapters stored at download time, covers through the cache, download status feeding the car's Downloads tab. Exit: checklist items 12 and 13, and an aeroplane-mode drive on the DHU with `restrict all`.

### A6. Reader (6-10 days)

`components/ReaderStage.qml` extraction, `mobile/ReaderPage.qml`, sheets, tap zones, `pageText`, Read Along transport (talks to the core over IPC for the audio position), Listen with the screen on, performance measurements. The ebook pending store stays UI-owned, the audio one core-owned; both obey the baseline rule. Exit: checklist items 16 to 19.

### A7. Release (5-8 days, plus the Play test period and car review)

Adaptive icon (the current icon is placeholder artwork, a release blocker already listed in `docs/known-gaps.md`), monochrome attribution icon, signing, AAB, Play listing with Android for Cars declared and the closed test, release APK, `docs/build-android.md`, notices, changelog section.

### Later (8-14 days)

Background TTS with its own session, widgets, SD card, two-page tablets, and, if wanted, a separate Android Automotive OS build (section 16.10).

## 15. Headless core: what lives where

### 15.1 What must work with no Activity and no Qt UI

Swipe-away keeps playing. Android Auto, a Bluetooth button or the assistant cold-starts the service and gets: a browse tree, search, play at the saved position, pause, seek, chapter navigation, speed, sleep timer, bookmark, and correct progress sync with offline queueing and session reopen. Everything on that list is logic Oriel already has in C++ (`PlayerController`, `AbsClient`, the pending store, `OfflineBackend`, `LibraryCatalog`). The design question is whether the service reuses it or reimplements it.

### 15.2 Options

| | Q: Qt core headless in the service, UI is a client | S: one process, one Qt instance | K: Java port of the core in the service | Qt-free C++ sync core via JNI |
|---|---|---|---|---|
| Idea | Service process runs a `QCoreApplication` hosting `OrielCore`; the UI process holds proxies | Activity and service share the process; Qt keeps running after the Activity is gone | Reimplement ABS client, session, sync, pending store, `PlayerController` logic in Java | Rewrite `AbsClient` and the sync rules without `QNetworkAccessManager` so Java can call it |
| Code written twice | None | None | ABS API, auth, session, sync and baseline rule, offline queue, chapter and sleep logic, search; the UI process still needs its own `AbsClient` for catalog, downloads and ebooks, so the API layer exists twice in one app | Network layer twice (desktop keeps Qt) |
| Extra effort over a plain one-process design | 16 to 24 days in A2 plus 3 to 5 in A1 | 0 to 4 if it works; unknown if it does not | About 14 to 20 days for the port, plus 4 to 6 for the UI to drive a Java core, minus about 5 for the IPC it replaces: roughly 7 to 10 days more than Q up front | 10 to 15 days, and the result is still not shared with the Qt UI |
| Cold start (Auto, headset) | Java answers browse from a snapshot; play waits for Qt to boot, about 1 to 2 s (estimate, spike question 7) | Same, or none if the process is warm | Under 300 ms, no Qt | Under 300 ms |
| Memory | Second Qt instance without QML, estimate 30 to 60 MB | One instance | Small | Small |
| Main risk | Qt in a service without an Activity is unproven for this kind of app (R1) | Qt ending the process with the Activity (spike question 1); probably unsupported | Drift between two implementations of the sync rules, which are the hardest part to get right | Same duplication, more cost |
| Desktop tests cover it | Yes, the same code | Yes | No, needs JVM tests | Partly |

### 15.3 Recommendation

Option Q, gated by the A0 spike, and take option S for free if the spike shows it works (then IPC and the second Qt instance disappear and about 8 to 12 days come back). Reasons:

1. Sync correctness is the part most likely to be wrong (section 8), it is already written and tested in C++, and it changes with the server. Two copies is the expensive kind of duplication.
2. The service needs most of what `PlayerController` does anyway (chapter tracking, listened-time accounting, sleep fade, bookmarks), because once the service owns playback the UI cannot be the brain.
3. Desktop `ctest` keeps covering the logic that the car runs.

Fallback: option K if A0 questions 1, 2 or 7 fail. Its numbers are in the table; the extra cost is real but it removes the Qt-in-a-service risk entirely and gives the fastest Auto cold start. The sync rules would then be specified in section 8 once and implemented twice, with a shared test vector file used by both test suites. The Qt-free C++ core is not recommended.

### 15.4 The split under option Q

| Layer | Contents |
|---|---|
| Java, service process | `PlaybackService` and the Media3 session; ExoPlayer, audio focus, notification, wake lock; `BookPlayer`; `LibraryCallback` (browse, search, resumption, package validation, root hints); `CoverProvider`; `TokenVault`; media button preferences and custom commands; the browse snapshot reader; the `CarConnection` check; `CoreHost` that boots the core and relays calls and callbacks on one queue |
| C++ core, service process (`OrielCore`) | `PlayerController` (position, chapters, accounting, sleep timer, bookmarks, speed), `AbsClient`, sessions, sync and pending stores, `OfflineBackend`, `DownloadManager`, `LibraryCatalog` with persistence and `search()`, browse snapshot writer, `Media3AudioOutput`, `AndroidMediaSession` |
| C++ UI process | `CoreClient` proxies: `player`, `library`, `session`, `downloads` with the same QML-visible properties and invokables as today, plus `ReaderController` (reader stays local, it only needs the audio position over IPC for Read Along), `ReaderListen`/TTS, QML |

Rules:

- Single writer. Only the service writes audio progress and uploads it. The UI sends commands (play this book, seek, set speed, add bookmark) and receives state. Ebook positions are written by the UI process, in their own pending file, with the baseline rule per kind (section 8). Auth tokens are held by the core; the UI asks for the current token and reports a 401 back instead of refreshing on its own.
- State flows one way as property change notifications. Position is pushed at 4 Hz while a UI client is connected and visible, otherwise not at all.
- IPC is chosen in A0 (question 8): Qt Remote Objects if it builds for Android in 6.12 (not checked), otherwise `QLocalSocket` with versioned JSON messages. The protocol has a contract test that also runs on desktop with the core in a thread, so the mock harness exercises the same path.
- The core never touches QML or `QGuiApplication`. The UI process may be absent for days.
- The persisted catalog and the snapshot are written by the core only; the UI reads through the proxy.

### 15.6 As built: core IPC (A2, S3)

Decision: `QLocalSocket` with versioned JSON frames, not Qt Remote Objects (reasons in `ipc-protocol.md`: the model replicas and synchronous QML helpers). `src/app/remote/` holds `CoreServer` (core process; mirrors the player, session, downloads and catalog properties, four models and the book list; whitelisted commands; position at 4 Hz only while a client is visible), `CoreClient` with `RemotePlayer`, `RemoteSession`, `RemoteDownloads`, `RemoteCatalog` proxies and a real `LibraryModel` fed with the replicated books (so rows, roles, `isEbookOnly`, groups, search and sort need no QML change), `RemoteAppContext` (the UI process wiring, reader included) and `core_process` (`oriel --core`). `oriel --remote` runs the unchanged QML against a core child process on the desktop; the default desktop mode is untouched.

Deviations and notes:

- The contract test runs core and client on one event loop over a real socket instead of a second thread (the mock server and the fake output are single-threaded); the socket is the contract.
- Library view state (search text, sort, filters) lives in the UI's replica, not in the core. The core's own `LibraryModel` keeps its defaults, which the browse snapshot and Auto use.
- Ebook reading positions are written by the UI process through its own `AbsClient` (`RemoteAppContext`), as section 15.4 says; their own pending file is still to be done in A4. Audio progress has no path from the UI.
- Commands sent while disconnected are dropped, not queued. Settings (`set`) are the exception: the newest value per property is sent after the next connect (15.8).
- Not covered on a device yet: S2's service hosts `CoreServer` on the Android socket path, and the UI process side is built but not yet run on the phone.

### 15.7 As integrated (A2, 2026-12-18)

The three pieces run together in the real app: see `a2-results.md` for the evidence and `../build-android.md` for the process layout and the socket (`<filesDir>/core.sock`). Deviations from the text above: `PlaybackService.onCreate` calls `CoreHost.ensureStarted` (a media button or the car must boot the core, not only the UI); the UI starts and binds `CoreService` through `org.oriel.UiLauncher` (the bind holds the core's priority while the UI is alive); a UI `player.loadBook` plays when loaded while the core's own restart paths only park the book; the core parks the last played book once the session is restored after a restart.

### 15.8 As built: backend glue for the phone UI (A4, 2026-12-18)

The QML in `qml/mobile/` expected objects the C++ did not have; they exist now, identically in the core process and in the UI process (contract tests in `tests/remote/tst_remote.cpp`, unit tests next to each part). Wire details and the settings table: `ipc-protocol.md`.

- **Library**: `LibraryModel` gained `loading`, `error`, `refresh()`, `itemDetail()` / `itemDetailReady`, and the role `lastUpdate`. `OrielCore::wireLibrary` connects them to the catalog and `AbsClient::fetchItemDetail`; `CoreServer` answers `library.itemDetail` with a `detail` message and `CoreClient` feeds the replica. `OrielCore::noteListening` stamps `lastUpdate` (and progress) when playback starts, pauses and ends, not on a timer, so a progress sort or a filter does not rebuild the list while it plays. `HomePage` reads the `lastUpdate` role (it read `updatedAt` before).
- **Downloads**: `freeBytes` / `deviceBytes` come from `QStorageInfo` of the downloads volume (cached for 2 s). `wifiOnly` is persisted (`downloads/wifiOnly`, default true). The policy is `DownloadManager::setHold` driven by `INetworkMonitor` (`src/app/network_monitor.h`): desktop and tests use `UnmeteredNetworkMonitor`; Android uses `ConnectivityManager.isActiveNetworkMetered()` over JNI (`src/app/android/network_monitor_android.cpp`, needs `ACCESS_NETWORK_STATE`, added to the manifest), polled every 10 s only while something is waiting. A held book reads `queued`, which the Downloads page already shows as "Waiting for Wi-Fi". The model roles and `revision` were already what the page needs.
- **Playback settings**: `PlayerController` has `headsetMode`, `skipBackSec`, `skipForwardSec`, `pauseOnUnplug`, `defaultRate` (the Java side is untouched). `MediaSessionBridge` maps next / previous to `mediaNext()` / `mediaPrevious()`. Desktop MPRIS keeps chapters; the Android service core starts with `skip` (`serviceCoreOptions`). `audioBecomingNoisy()` is the hook the Media3 output calls on `ACTION_AUDIO_BECOMING_NOISY` (the Media3 service already handles the unplug itself, section 5.9; making its callback call this hook so the setting is honoured is Java work for A3/A5, nothing in C++ is missing).
- **Platform**: `platform` context property (`PlatformServices`, `src/app/platform_services.h`): `fontScale` (Android `Configuration.fontScale`, re-read when the app becomes active), `canOpenAppInfo` and `openAppInfo()` (`ACTION_APPLICATION_DETAILS_SETTINGS`). `MobileWindow.fontScale` binds to it. **Safe area needs no C++**: Qt 6.12 ships the `SafeArea` attached type (`QQuickSafeArea`), which `MobileWindow` already uses.
- **Verified vs compile-only**: everything above runs under the desktop tests except the two Android JNI files, which were compiled with the NDK clang (`-fsyntax-only` against the Qt 6.12.1 Android headers) and not run; A5 verifies them on the phone.

### 15.5 What this costs, summed

| Item | Days |
|---|---|
| `AppContext` split, catalog persistence, `search()`, snapshot writer (A1) | 3 to 5 |
| Service-hosted core boot, `CoreHost`, lifecycle (A2) | 4 to 6 |
| IPC protocol, proxies, reconnection, contract test (A2) | 6 to 9 |
| Media3 service and bridge, same as the one-process plan (A2) | 8 to 12 |
| Android Auto (A3) | 7 to 11 |
| Total added over the previous 40 to 63 day plan | 22 to 34 |

### 15.6 As built in A2: the core host (2026-12-18)

Code: `src/app/android/` (`core_host.*`, `last_played.*`, built as `oriel_core_host`; everything except `startCore`, `runServiceMain` and the JNI calls also builds on a desktop and is covered by `tests/app/tst_core_host.cpp`), Java in `packaging/android/src/org/oriel/core/` (`CoreService`, `CoreHost`, `TokenVault`).

- **Process.** `:core` holds the Media3 `PlaybackService` and the Qt core. `main()` sees `-service` and calls `abp::android::runServiceMain(argc, argv)`: a plain `QCoreApplication` (no `QGuiApplication`, no QtQuick), `startCore(dataDir)`, `CoreHost.onNativeReady(true)` once the event loop runs, `exec()`, `stopCore()` on `aboutToQuit`. `startCore` is `startCoreWith` plus the Android parts: `createMedia3AudioOutput`, `createAndroidMediaSession`, `createAndroidTokenStore`. The desktop test calls `startCoreWith` with fakes.
- **Core options** (`serviceCoreOptions`): `writerMode` Enforce, `browseSnapshot` and `persistCatalog` on, `player.autoPlayOnLoad` **off**. Data dir is `Context.getFilesDir()`; `catalog.json`, `browse.json`, `lastplayed.json`, `writer.lock` sit in it, downloads in `downloads/`, covers in `covers/`, settings and the session (server url, user name; never a token) in `core-settings.ini` and `core-session.ini`. One small hook was added to `OrielCore`: `CoreOptions::mediaSessionImpl`, so the Android session object is used instead of `createPlatformMediaSession`.
- **No autoplay anywhere.** The desktop `PlayerController` plays when a book finishes loading; the service core does not. `abp::android::loadBook(id, thenPlay)` loads and parks, and plays only when asked (a user "play this book"); `loadLastPlayed()` parks the last book. Callers that used `loadBook` for "play" must pass `thenPlay` or call `play()`.
- **Java.** `CoreService extends QtServiceBase` and runs `super.onCreate()` on its own thread (the A0 workaround: Qt 6.12.1 blocks the calling thread until native `main()` returns). It does not call `startForeground`: the Media3 service owns the foreground notification while playing. `CoreHost.ensureStarted(Context)` is idempotent, non-blocking and callable with no Activity (from the playback service on a media button or a browse bind): it tries `startService`, and when the system refuses a background start (`BackgroundServiceStartNotAllowedException`, which the phone really did on a cold start from a broadcast) it binds instead, which keeps the service created. `isReady()`, `state()`, `addListener(Listener)` (ready or failed, main thread, replayed to late listeners), `awaitReady(ms)` (not on the main thread), `readyAfterMs()`. The state is a static in the process, so it must be called from `:core` (it is for `PlaybackService`); a caller in another process uses IPC.
- **Last played.** `LastPlayedTracker` writes `lastplayed.json` (`bookId`, `title`, `author`, `positionSec`, `durationSec`, `savedAt`) when playback pauses or stops (the book is still loaded then), when a book loads, and every 15 s while playing; stopping never erases it. `CoreHost.lastPlayed(Context)` reads the file straight from disk, falling back to the newest entry of `downloads/audio-positions.json`, so `onPlaybackResumption` can answer on a cold start before Qt is up and with no native code. The position the player resumes at is still the one `OfflineBackend` and the server decide when the book loads.
- **Measured on the S26 Ultra (debug build, harness with stub audio, signed in, 185 books loaded):** `ensureStarted` to READY 72 to 131 ms after the process exists (about 600 ms from an `am broadcast` to READY including the broadcast and process start); `dumpsys meminfo` of `:core`: PSS 40 to 47 MB (RSS about 135 MB, mostly shared libraries), inside the 30 to 60 MB estimate of 15.2; `kill -9` of the core and a new `ensureStarted` restore the last book record with nothing loaded and nothing playing; removing the dummy Activity's task leaves the core process alone. Android's app freezer froze the cached `:core` process about 7 s after its only caller went away (no foreground component): expected for an idle core, and the reason the playback service must hold the foreground whenever the core has work.
- **Regression test for the A0 workaround:** `tools/android-harness/a2-harness/core/run-tests.sh` fails when the core is not READY within `READY_DEADLINE_MS` (5 s), when a broadcast to `:core` is not answered while Qt boots, or when an ANR is logged. The negative control (calling `super.onCreate()` on the main thread) was run once and fails both of the latter.

## 16. Android Auto

Android Auto is a required v1 feature. Everything on the car screen is rendered by Android Auto from data the service publishes, so no QML and no Qt rendering are involved; the work is in the Media3 service and the core behind it.

### 16.1 Scope

In: audiobook browse, search, play, pause, seek, chapter navigation, skip back and forward, speed, sleep timer, bookmark, resume where the user left off, offline playback of downloaded books, voice "play X". Out: the ebook reader, Read Along, text-to-speech, any text entry, any settings. The car shows audiobooks only; titles that are ebook-only are not listed.

### 16.2 Manifest and packaging

Verified against developer.android.com on 2026-12-18:

- `<meta-data android:name="com.google.android.gms.car.application" android:resource="@xml/automotive_app_desc"/>` inside `<application>`, and `res/xml/automotive_app_desc.xml` containing `<automotiveApp><uses name="media"/></automotiveApp>`.
- The service is `exported="true"` with intent filters for `androidx.media3.session.MediaLibraryService` and `android.media.browse.MediaBrowserService`, `foregroundServiceType="mediaPlayback"` and the two foreground-service permissions (the Media3 guide recommends both actions). The lint warning about an exported service without a permission is expected; access control is done in `onGetLibraryRoot` by package validation.
- Required icons: a launcher icon (the app icon, or `android:icon` on the service) and a monochrome attribution icon via `<meta-data android:name="androidx.car.app.TintableAttributionIcon" android:resource="@drawable/...">`. Optional: `android:label` on the service for the car name, and a `com.google.android.gms.car.application.theme` meta-data pointing to a style with `colorAccent` for the accent colour. The tab icons must be monochrome, preferably white vectors, with short labels.
- Package validation: return a root quickly for Android Auto, system callers, Google Assistant and the Media Controller Test, and `null` for others. The allow-list uses the same logic as the Universal Music Player sample (`PackageValidator`): system UID, platform signature, a list of package names with certificate checks. Do not do sign-in checks or any slow work in `onGetLibraryRoot`; do them in `onGetChildren`. The Assistant package names differ between phone and AAOS and must be taken from the sample at implementation time.
- Is Auto a separate build? No. Same APK or AAB. Play handles it through the manifest entry and the car review (section 16.9).

### 16.3 Browse tree and the snapshot

Root children are tabs. Android Auto sends a root hint with the limit on root children (expect 4) and the allowed flags (browsable only); read it with a default of 4. Oriel uses exactly four:

| Tab | Content | Item type | Style |
|---|---|---|---|
| Continue Listening | In-progress audiobooks, most recently listened first, up to 20 | playable books | list |
| Recently Added | Newest audiobooks, up to 30 | playable books | grid (covers matter here) |
| Library | Series, Authors | browsable folders, then playable books (series in volume order; authors by name; a letter-range bucket level appears above 100 entries) | list for folders, grid for books |
| Downloads | Downloaded audiobooks, all of them | playable books | list |

Rules:

- A book is a playable leaf, not a browsable item. Chapters are not in the tree; they are the queue (section 16.5).
- Media ids are opaque strings (`book:<itemId>`, `series:<id>`, `author:<id>`, `tab:continue`). Playing `book:<id>` always means "resume at the saved position", never from the start.
- Android Auto and AAOS do not paginate and the docs say limits per level are strict (the numbers are not in the page I read; see 16.11). Lists are capped and ordered so that the first screen is the useful one. Anything deeper is reachable by voice.
- The tree is served from a disk snapshot, not from a live call. The core writes `browse.json` (the four tabs fully expanded for the capped lists, plus per-item completion and download state) after every catalog refresh and every progress change that moves an item across a list boundary. `LibraryCallback` reads it in Java on the service thread, so the car gets its first answer in tens of milliseconds even when Qt is still booting or the network is down. When the core is up it refreshes and calls `notifyChildrenChanged`. If there is no snapshot yet (first run, signed out) the callback returns an error result with a message (section 16.7), not an empty list.
- Root hints `EXTRA_OFFLINE`, `EXTRA_RECENT` and `EXTRA_SUGGESTED` are honoured when their value is true (read the value, not the presence of the key, as the docs warn): offline returns Downloads only, recent returns the Continue Listening head, suggested returns the same.

Per-item extras (verified names): download status (`EXTRA_DOWNLOAD_STATUS` with `STATUS_DOWNLOADED`, `STATUS_DOWNLOADING`, `STATUS_NOT_DOWNLOADED`), completion status (`NOT_PLAYED`, `PARTIALLY_PLAYED`, `FULLY_PLAYED`) and completion percentage (0.0 to 1.0) for the progress bar in the browse view. For the bar to follow live playback the playing item's metadata must carry the same media id and the playback state must carry `PLAYBACK_STATE_EXTRAS_KEY_MEDIA_ID`; whether Media3's legacy bridge sets the second one automatically is unchecked (16.11). Completion indicators do not show in the playback view.

### 16.4 Voice search ("play X")

Android Auto and the assistant deliver a request as a play-from-search with a query string and optional structured extras (album, artist, genre, playlist, title); Media3 surfaces it as a `MediaItem` whose `requestMetadata.searchQuery` is set, for the session callback to turn into real items (`onSetMediaItems`/`onAddMediaItems`). The docs require an empty query to be handled ("play some music").

- Empty query: resume the last book at its position; if none, the head of Continue Listening; if none, an error message.
- Query: `LibraryCatalog::search` returns a ranked item. Order: exact title, then series (play the first unfinished volume), then author (the unfinished title with the latest progress, else the first), then fuzzy title. Structured extras (title, artist as author, album or playlist as series) bias the match.
- Never block the callback. Return a future, report buffering while the core resolves, and send a non-fatal error ("No audiobook called X") when nothing matches. The docs set a Tier 2 requirement that voice commands work (VC-1).
- Generic commands ("pause", "next chapter", "skip forward 30 seconds") arrive as ordinary session commands and need no extra code, as long as the matching commands are advertised.
- Browsable search results (a search button in the car with results on screen) are optional; implement `onGetSearchResult` with the same ranking in the second pass if time allows. Not required for v1 exit.

### 16.5 Playback state, chapters and custom actions

- Metadata: title is the chapter title, artist the author, album the book title, artwork the cover (16.6), duration the chapter's. The seek bar therefore reads chapter-relative time, as in the phone Now Playing sheet. The book's total progress is not shown in the car.
- Queue: `BookPlayer` exposes the chapters as the playlist, so the car's queue view lists them and the playing chapter gets the now-playing indicator. The queue is capped around the current chapter (for example 50 chapters either side) because the queue size limit is not verified.
- Standard actions advertised: play, pause, stop, play from media id, play from search, skip to next and previous (chapter in the car), seek, skip to queue item.
- Custom actions (media button preferences; Media3 mirrors them to the platform session's custom actions for older controllers): skip back and skip forward by the configured seconds (30 by default) in the backward and forward slots, and in the overflow: speed (taps cycle 1.0, 1.25, 1.5, 1.75, 2.0 and back; the label shows the current value), sleep timer (cycles 15, 30, 60 minutes, end of chapter, off; the label shows what is set), bookmark (adds a server bookmark; the label changes to "Bookmarked" for three seconds as the only confirmation, since the car has no toast). Icons are vector drawables, mapped to `CommandButton.ICON_*` constants where one fits, with separate icons for on and off states. These are new behaviours, not replacements for standard controls, as the docs require. Only the buttons the controller can show are sent; the car decides how many fit and moves the rest into the overflow in the order given.
- Previous and next chapter use the reserved slots: the session extras `SESSION_EXTRAS_KEY_SLOT_RESERVATION_SKIP_TO_NEXT` and `..._PREV` keep the layout stable when a book has a single chapter.
- Initial state: paused or idle at the last position, never playing. `STATE_NONE` only when there is nothing to play, because it disables the playback UI.
- Errors: map the core's states onto Media3 errors. Signed out or 401 becomes a non-fatal `ERROR_SESSION_AUTHENTICATION_EXPIRED` with the message "Sign in to Oriel on your phone. Only look at your phone when it is safe to do so." (quality item VI-1); network failure on a streamed book becomes a readable playback error and, if the book is downloaded, never happens.

### 16.6 Artwork and styles

- Cover art is served by `CoverProvider`, a small exported `ContentProvider` that streams files from `CoverCache` (fetched with header auth by the core). Items carry `content://` artwork URIs. No tokenised http URLs, so Auto never sees the token (the same rule as the media session in section 5.2). Covers are downscaled to about 512 px on the long edge before serving; large bitmaps over Binder are avoided by using URIs. Whether Auto reads the provider without extra grants is unverified (16.11).
- Content styles are set through root extras: browsable items as list, playable items as grid for Recently Added and Library books and as list for Continue Listening and Downloads (per-item overrides on the folder items). Group titles (`CONTENT_STYLE_GROUP_TITLE`) can split the Library tab into "Series" and "Authors".
- Tab and folder icons: white vector drawables the system can tint (VD-2); tab labels one or two short words.
- No animated graphics, no auto-scrolling text (SA-1, ST-1); titles are plain strings.

### 16.7 Offline-first, startup and autoplay

- Startup scenarios the docs say must work: the service starts before any Activity exists, starts when no Activity can be shown, and starts when the user is not signed in. Tested after a force stop and after clearing app data.
- Network state decides content, not errors: offline, the Continue and Recent lists are filtered to downloaded books (or items carry `STATUS_NOT_DOWNLOADED` and are not offered as playable), the Downloads tab is complete, and nothing shows a spinner waiting for the network. Progress made offline goes to the pending store and uploads later, exactly as on the phone.
- No autoplay (quality item MA-1): connecting to the car never starts audio. Only an explicit play, a media id selection, a search, or a car resume request starts playback. `onPlaybackResumption` restores the last book and position and prepares it paused unless the request is an explicit play.
- Delayed response: buttons within 2 s, launch within 10 s, content load within 10 s (DR-1 to DR-3). The snapshot and a warm-up call from `onGetLibraryRoot` that starts the core boot are how these are met; measure on the slowest phone available in A3.
- Interruptions: navigation prompts, calls and other apps work through audio focus as on the phone (section 5.3). A speech content type makes the system pause rather than duck for a navigation prompt, which is right for spoken books.

### 16.8 Driver distraction

- Audiobook only. The reader, Read Along and Listen (TTS) do not exist in the car, and while the phone is projecting (`CarConnection` type is projection) the app disables starting Listen (TTS), because the docs say in-app media playback while driving is allowed only for media apps through the browser service and session, and the phone-side TTS player is not one. This is my reading of that rule, not a stated TTS rule; confirm with the Play review.
- The app has no alarms, so the alarm rule (no audio from an alarm while projecting) is trivially met; the sleep timer only stops playback.
- No media ads, so the advertisement metadata key is not used.
- Everything the driver can touch is system UI. Our text is short: titles and chapter names as given by the server, no custom text on the car screen.
- If the user must act on the phone (signing in again, a permission), the message tells them to look only when it is safe.

### 16.9 Play requirements, quality checklist and testing

Play (verified on 2026-12-18):

- Apps for cars get an additional manual review beyond normal Play review. Failures arrive by email to the Play Console account.
- After submission, updates to the app are not distributed on any device until the car review passes. Do not prototype Android Auto on the production listing; use Internal App Sharing or the internal test track. This is why Auto is a release gate (risk R15) and why the first Play upload should come after the DHU checklist is green.
- In a real car the app must come from a trusted source such as Play, except that Android Auto's developer mode has an "Allow unknown sources" option that lets media apps installed from an APK run. Users who install the release APK must therefore enable Android Auto developer mode first; the README and `docs/build-android.md` must say so.
- Media apps used while driving must meet every applicable Tier 2 ("car optimized") item to be accepted. The ones that bite: MA-1 no autoplay; VC-1 Gemini and Google Assistant voice commands; DR-1/2/3 response, launch and load times; SA-1 no animation; ST-1 no auto-scrolling text; AD-1 and NA-1 no text ads or notification ads; IN-1 only relevant notifications; VD-1 to VD-3 contrast, white icon sets and system-optimisable colours; GB-1 disabled elements are non-functional; VI-1 a message when the user must go to the phone; EP-1 and EP-2 the app works as listed and restores state on relaunch.

Checklist for A3 exit:

1. DHU, touch and rotary (`-i rotary`) input; 800x480, 1280x720 and 1920x1080; day and night.
2. Tabs: four, labelled, icons tinted; each loads inside 10 s from a cold service, with the phone offline and with it online.
3. Play from each tab; the book resumes at the saved position, not at 0.
4. Voice with the DHU microphone: an exact title, a series name, an author, an empty "play an audiobook", a misspelt title, and a title that does not exist (gets an error, no crash). `mic play` with prerecorded files, and live `mic begin`.
5. Controls: play, pause, previous and next chapter, skip back and forward, speed, sleep timer, bookmark; state labels update; seek bar is chapter-relative; queue lists chapters.
6. `restrict all` in the DHU (driving restrictions): nothing else is reachable; `focus audio off` and on.
7. Cold start: force stop the app, clear data, signed-out state, service before any Activity; each shows a sensible message or tree, never a crash.
8. Offline: aeroplane mode with a downloaded book, Downloads tab and Continue filtered; positions upload after reconnecting.
9. No autoplay on connect and on reconnect; sleep timer end stops audio.
10. Media Controller Test (below) all verification tests pass.
11. Internal-track build in a real car, one drive, on the maintainer's car.

Tools:

- Desktop Head Unit: installed from Android Studio's SDK Manager (SDK Tools, Android Auto Desktop Head Unit Emulator) to `SDK_LOCATION/extras/google/auto/`. The phone needs developer mode, Android 10 or later signed in to Play with Android Auto updated, and Android Auto's own developer mode (tap the version 10 times). Connect with `./desktop-head-unit --usb` (accessory mode, recommended for DHU 2.x) or start the head-unit server in Android Auto's developer menu, `adb forward tcp:5277 tcp:5277` and run `./desktop-head-unit`. On Linux it needs glibc 2.32 or later and the libc++ and libc++abi libraries. Useful commands: `keycode media_play_pause`, `mic play file.wav`, `night`, `restrict all`, `focus audio off`, `screenshot`, and `sleep`; the console reads a script from stdin, so a smoke run can be scripted. `playbackstatus = true` in the config opens a window with the session's playback status. The phone has to be attached to the machine that runs the DHU, which also needs a display.
- Media Controller Test (from the `android-media-controller` repository): needs the Notification Listener permission, and the app must allow it in `onGetLibraryRoot`. It shows playback state and metadata, can call play, play from search, play from media id, pause, skip, seek, audio focus, walk the browse tree and search, and runs one-click verification tests for those actions. Add its package to the validation allow-list for debug builds.
- `adb shell dumpsys media_session` for state; JVM unit tests for `LibraryCallback` with a fake core (tree shape, caps, root hints, offline filter, snapshot parsing, search ranking, media id round trips).

### 16.10 Android Automotive OS: not a goal

AAOS is the car's own operating system, installed apps run on the car, not projected from a phone. It needs a separate automotive build and listing (the app must be a standalone, car-optimised APK declared with the automotive feature, with its own review and screenshots, quality item EP-4), and Qt for Android is not something I found any AAOS statement for. Oriel does not target it in v1 or "later". The Media3 service and browse tree are the same code a future AAOS build would use, so nothing here prevents it.

### 16.11 Confidence and what to verify

High, read on developer.android.com on 2026-12-18: the manifest entries and `automotive_app_desc.xml`; the two intent filters; the root hints (limit of four, browsable only); content-style, completion and download-status extras; `onPlayFromSearch` semantics including the empty query; the required standard actions and the reserved slots; custom actions needing vector icons; no-autoplay rule and initial states; DHU installation, connection modes, commands and Linux requirements; the Media Controller Test's features; Play's manual car review, update holding, unknown-sources option and the quality item list.

Medium: the Media3 names for the service callbacks (`onGetLibraryRoot`, `onGetChildren`, `onGetSearchResult`, `onSetMediaItems`, `onAddMediaItems`, media button preferences and slots are in the current Media3 pages; `onPlaybackResumption` was not on the pages I read); that Media3 mirrors media button preferences to custom actions Android Auto shows; the effort numbers.

Unverified, check on the DHU or in the docs before building on them. Status after A3b (2026-12-18; "device" means the Samsung phone, headless, no Android Auto session):

- The per-level item limit and the number of custom actions Auto shows before the overflow: STILL OPEN. The Google design pages linked from the docs (`developers.google.com/cars/design/android-auto/apps/browsing-views`) carry no numbers, and the playback interaction page is gone (404). The DHU decides: count the buttons on the playback screen and the list length on the Library tab (checklist item P5). The design keeps all five buttons in the overflow-ordered list, most important first, so a short row loses the least useful.
- Whether the live browse progress bar needs `PLAYBACK_STATE_EXTRAS_KEY_MEDIA_ID` set by us: RESOLVED, nothing to set. Media3's legacy bridge fills the playback-state extras and the metadata with the current item's media id; `BookPlayer` gives every chapter the id `book:<bookId>` (the same id as the browse item), and the device shows `MEDIA_ID=book:<id>` in the metadata and in every queue item (`dumpsys media_session`, probe). Whether the car then draws the progress bar and the now-playing mark on the right browse row is a DHU check (P6).
- Whether Auto loads artwork through an exported `ContentProvider` without grants, and what size it accepts: PARTLY. The pattern (an exported provider, content URIs in metadata) is the one the docs show; no grant API exists for a car host that is not a bound client of ours, so the provider is exported and checks the caller itself (16.13). Size: the docs give no number; the core caches 512 px covers and the provider scales anything over 600 KB down to 512 px. Whether Android Auto's process passes the caller check on a phone where it is not a system app needs the DHU (P3); the list of package names is in `CoverProvider`.
- The queue size limit and how Auto behaves with a 100-chapter queue: STILL OPEN (no number in the docs). The queue is capped at 50 chapters each side of the current one (101 items). If the DHU shows a problem, lower `SessionModel.QUEUE_RADIUS`.
- `CommandButton.ICON_*` for 30 second skips: RESOLVED. Media3 1.11.1 has `ICON_SKIP_BACK_30` and `ICON_SKIP_FORWARD_30` (read with `javap` from the cached jar), plus `ICON_PLAYBACK_SPEED_0_5` to `_2_0`, `ICON_BOOKMARK_FILLED` and `_UNFILLED`. There is no timer icon, so the sleep timer uses two own vector drawables (`ic_oriel_sleep_off` and `_on`) through `setCustomIconResId`.
- That `CarConnection` can be read without the Car App Library: RESOLVED, yes. `CarConnection` queries the Android Auto host's content provider (`content://androidx.car.app.connection`, column `CarConnectionState`: 0 not connected, 1 native, 2 projection) and listens for the broadcast `androidx.car.app.connection.action.CAR_CONNECTION_UPDATED`. `CarState` does the same with the framework only, behind a `<queries><provider>` entry. On the device the provider exists (Android Auto is installed) and reports "not connected" outside a car. Nothing depends on it for correctness; it is there for logging and for the UI work (A4) to use.
- Gemini and Google Assistant package names for validation: RESOLVED for the phone: `com.google.android.googlequicksearchbox` (mobile, including Gemini) and `com.google.android.carassistant` (AAOS), with the certificate hashes in `developer.android.com/media/implement/assistant` (fetched 2026-12-18). This is A3a's validator; `CoverProvider` also lists them.
- Android Auto's behaviour with the sideloaded APK and the unknown-sources option on the maintainer's car and phone: STILL OPEN (needs the car).
- Qt specifics in section 15 (spike questions 1, 2, 7, 8): answered in A0 and A2 (`a0-results.md`, `a2-results.md`).
- Other findings of A3b, now verified on the device: Media3 1.11.1 mirrors only session-command buttons to the platform session as custom actions. A button bound to a player command (seek back) appears only as the `ACTION_REWIND` bit, which the car does not draw, and a button given only the secondary back or forward slot is dropped from the custom actions. The five Oriel buttons are therefore session commands with `setSlots(SLOT_BACK_SECONDARY, SLOT_OVERFLOW)` (skips) or `SLOT_OVERFLOW`, and all five arrive as custom actions in that order.

Resolved on 2026-12-18 (A3a): the Auto and AAOS limit on items per level is still not given as a number on the pages read ("strict limits", see Android for Cars design pages); Auto and AAOS do not paginate and `page`/`pageSize` must not be relied on (Android for Cars "content hierarchy" page); Assistant package names `com.google.android.googlequicksearchbox` and `com.google.android.carassistant` (Assistant guide, signatures section); the root hint keys are `androidx.media.MediaBrowserCompat.Extras.KEY_ROOT_CHILDREN_LIMIT` and `..._SUPPORTED_FLAGS` (read through `MediaConstants.EXTRAS_KEY_ROOT_CHILDREN_LIMIT` in Media3); the empty-query rule (play audio at once, "current" media, else something) and the extras `EXTRA_MEDIA_ARTIST/ALBUM/TITLE/PLAYLIST/GENRE` for Auto and AAOS; Media3 1.11.1 has `onPlaybackResumption(session, controller, isForPlayback)`, `MediaSession.sendError`, `isAutoCompanionController`, `LibraryParams.isOffline/isRecent/isSuggested`. Still open: queue size, custom action count, whether Auto reads the covers provider, progress bar media id extra, 30 s skip icon, `CarConnection`.

### 16.12 Sources (checked 2026-12-18)

- developer.android.com/training/cars/media (overview, MediaLibraryService support), `/configure-manifest`, `/auto`, `/create-media-browser/content-hierarchy`, `/content-styles`, `/enable-playback`, `/voice-actions`, `/distraction-safeguards`
- developer.android.com/training/cars/testing (developer mode, unknown sources, startup scenarios) and `/testing/dhu`
- developer.android.com/docs/quality-guidelines/car-app-quality (tiers, media items, FAQ on Play review)
- developer.android.com/media/media3/session/serve-content and `/control-playback` (MediaLibraryService, media button preferences, custom commands, errors)
- developer.android.com/media/optimize/mct (Media Controller Test)
- Not fetched, referred to by those pages: Android for Cars design pages for browsing limits, the Universal Music Player sample.

### 16.13 As built in A3b (playback session, covers, packaging)

What the code does, so the section above can be read as intent and this as fact. Code: `packaging/android/` (`PlaybackService`, `BookPlayer`, `SessionActions`, `AutoSessionCallback`, `CoverProvider`, `CarState`, `PendingSyncJob`), `src/audio/platform/android/mediasession_android.*`, `src/app/oriel_core.cpp`, `docs/mobile/auto-checklist.md` for the hands-on tests.

- **Manifest.** `com.google.android.gms.car.application` meta-data with `res/xml/automotive_app_desc.xml` (`<uses name="media"/>`), `androidx.car.app.TintableAttributionIcon` pointing at the monochrome notification vector (this meta-data name was confirmed on `/training/cars/media/configure-manifest`), the exported `PlaybackService` with both intent filters and `foregroundServiceType="mediaPlayback"` (unchanged from A2, verified present), the exported `CoverProvider`, a non-exported `PendingSyncJob`, `ACCESS_NETWORK_STATE` and a `<queries>` entry for the car host provider. No debug hook is in the manifest; the `ABP_DEV_TOKEN` hooks stay in native code behind a build flag. The service has no `android:icon` or `label` of its own (the application ones are used), and no `colorAccent` theme yet (a styling item for A4).
- **Now Playing.** Per chapter item: title is the chapter title, artist the author, album the book title, artwork `content://<applicationId>.covers/<bookId>`, media id `book:<bookId>` (the same on every chapter, the uid stays `chapter:<n>`), duration and position relative to the chapter. The queue is the chapters around the current one. The device shows exactly this in `dumpsys media_session` and through a `MediaBrowser` client (`tools/android-harness/a3-harness/session`).
- **Buttons.** `SessionActions` publishes five buttons as media button preferences: skip back 30 s, skip forward 30 s (`ICON_SKIP_BACK_30`, `ICON_SKIP_FORWARD_30`), speed (cycles 1, 1.25, 1.5, 1.75, 2; label "Speed 1.25x"; `ICON_PLAYBACK_SPEED_*`), sleep timer (cycles 15, 30, 60 minutes, end of chapter, off; the label shows "Sleep in N min" or "Sleep after chapter"; two own vector drawables for on and off) and bookmark (label "Bookmarked" for 3 s). They are session commands handled in `AutoSessionCallback.onCustomCommand`; the new state comes back from the core, so a press changes the label only after the core did the thing. Verified on the device: all five appear as custom actions in order, speed and sleep cycled through the core and came back in the label, forward 30 moved the position by 30 s, bookmark created a server bookmark and the label flipped back after 3 s (the bookmark and the progress were deleted from the server afterwards). Previous and next chapter keep the standard slots; `SESSION_EXTRAS_KEY_SLOT_RESERVATION_*` (Media3 names `EXTRAS_KEY_SLOT_RESERVATION_SEEK_TO_NEXT` and `..._PREV`) keep them reserved.
- **No autoplay.** Nothing in this layer starts audio. The session state at connect is the core's: paused at the parked position, or idle with no book. A play request from a car arrives through A3a's `LibraryCallback`.
- **End of the book.** A finished book stays ready and paused at its end (not `STATE_ENDED`, which the platform maps to `STATE_STOPPED` and which could grey out the car's controls); the metadata carries `EXTRAS_KEY_COMPLETION_STATUS = FULLY_PLAYED`; the core restarts from the top on play. Compiled and reasoned, not seen on the device (the device build was replaced by the other agent's before the check).
- **Errors.** The core's last playback error reaches the session. A sign-in problem (401, 403, "sign in", "token") becomes the non-fatal `SessionError.ERROR_SESSION_AUTHENTICATION_EXPIRED` with the message "Sign in to Oriel on your phone. Only look at your phone when it is safe to do so."; a network failure becomes a `PlaybackException` with `ERROR_CODE_IO_NETWORK_CONNECTION_FAILED` and a message that says downloaded books play offline; anything else becomes a `PlaybackException` with the core's (already sanitised) text, cut at 140 characters. Compiled; the error path was not triggered on the device (a bad book id did not raise an error in the core).
- **CoverProvider.** Authority `<applicationId>.covers`, URI `content://<applicationId>.covers/<bookId>`. It streams `files/covers/<server>/<bookId>-512.img` (the core's `CoverCache`, per-server folder searched, newest wins) with the MIME type sniffed from the file header (JPEG, PNG, WebP); files over 600 KB (a downloaded original) are scaled to 512 px JPEG in the cache dir first. Read only; `query` answers `_display_name` and `_size`. A miss is a 404 and nudges `CoreHost.ensureStarted`. No token and no server address is ever in the URI. Access decision: exported (the car reads it from another process and there is no grant path), but `openFile` and `query` accept only this app, the system uid, packages flagged as system apps or updated system apps (Android Auto, System UI, Bluetooth, the Assistant, the shell for `adb shell content read`) and a short list of Google package names; any other app gets a `SecurityException`, which the probe app confirmed on the device. There is no listing, ids are validated against `[A-Za-z0-9_-]{1,100}`, so there is no path traversal (a `../x` request is a 404). The restriction is a privacy default, not a security boundary: covers are not secret. If Android Auto turns out not to pass the check on some phone, relax `checkCaller` to "any caller", which is what most media apps ship.
- **Covers on disk.** The core fills the cache it serves from: after every browse snapshot write, `OrielCore::prefetchSnapshotCovers` makes sure up to 60 books of the snapshot (Continue, Recent, Downloads first, then the other folders) have a 512 px cover, fetching with header auth or, for a downloaded book, copying its own cover into the cache slot (`CoverCache::adopt`), so the Downloads tab has art offline. Seen on the device: dozens of `-512.img` files after the first catalog load and `content read` returned a 512x512 JPEG.
- **CarState.** `CarState.query(ctx)` reads the host provider, `CarState.start(ctx)` follows the broadcast (see 16.11). Started by the service; informational.
- **Foreground and the frozen core.** The A2 issue was: after Media3 leaves the foreground following a pause, the system can freeze `:core`, and the 60 s retry for a pending position upload does not run until something wakes the process. Rule chosen: do not fight Media3's notification state (holding the foreground for a paused player works against the platform and the notification the user can swipe away); instead, when playback has stopped for 20 s and `audio-positions.json` has a dirty entry (`dirty` or `listenedDirty`, the `AudioPendingStore::needsUpload` rule), the service schedules `PendingSyncJob` (`JobScheduler`, any network). When a network exists the system starts the job, which calls `CoreHost.ensureStarted` and keeps the core alive for up to 8 minutes, checking every 5 s whether the queue is empty, then finishes (or asks to be rescheduled with backoff). The service also schedules it in `onDestroy` if work is pending. Trade-offs: no new library (WorkManager would add androidx.work and a boot receiver); a reboot loses the scheduled job, but the core uploads leftovers at its next start anyway and the file on disk is the source of truth; the job needs a network, which is exactly when an upload can succeed; the delay is the system's job scheduling, so an upload may wait minutes after the network returns. On the device (dev offline switch, play, pause, wait 20 s) the service scheduled the job when the queue held a dirty position (`dumpsys jobscheduler` lists `PendingSyncJob` with the network constraint satisfied); the system kept it waiting for the Doze constraint, and a forced run did not reach `onStartJob` while the phone was dozing, so the job's own body (waking a frozen core) was not seen running. In that test the core was still alive and uploaded by itself within a minute of the network coming back.
- **Merge notes.** `PlaybackService` here builds the session with `new AutoSessionCallback(new LibraryCallback(), actions)`; A3a's version passes the context (`new LibraryCallback(this)`), so the merged line is `new AutoSessionCallback(new LibraryCallback(this), actions)`. `AutoSessionCallback` forwards every other callback unchanged, including `onConnectAsync` (it adds the buttons to what the delegate accepted). Both agents added `ACCESS_NETWORK_STATE` to the manifest and the `COMMAND_SET_MEDIA_ITEM` set to `BookPlayer`; the lines are identical on purpose.
### 16.13 As built (A3a: browse, search, resumption, 2026-12-18)

Code: `packaging/android/src/org/oriel/LibraryCallback.java` (Media3 adapter), `Items.java` (media items and extras), `org/oriel/auto/` (pure Java: `MiniJson`, `BrowseSnapshot`, `SnapshotStore`, `SessionProbe`, `BrowseLogic`, plus `CoreBridge`, the two JNI calls), `src/app/android/auto_bridge.*` (C++ side). Tests: `packaging/android/test/AutoLogicTest.java` (`run.sh`, plain JDK, about 80 checks). Harness: `tools/android-harness/a3-harness/browse/` (a framework `MediaBrowser`/`MediaController` client, the same API surface Android Auto uses, driven by `am broadcast`, log tag `ORIELA3`).

- **Tree**: served from `browse.json` through a tiny own JSON parser (org.json is a stub on a desktop JDK). `SnapshotStore` re-reads when size or mtime changes; a `FileObserver` re-publishes subscribed parents with `notifyChildrenChanged`. Snapshot read plus a root answer took 2 to 61 ms on the phone (connect 15 ms). An unknown parent id is an error result, never an empty list.
- **Root hints** (read as values): limit (`MediaConstants.EXTRAS_KEY_ROOT_CHILDREN_LIMIT`, default 4), offline (root `root:offline` whose only child is Downloads), recent and suggested (root `root:recent`, one child: the head of Continue Listening). The tabs are in priority order so a smaller limit keeps Continue Listening.
- **Paging**: implemented (`page`/`pageSize`) but the Android for Cars docs now say Auto and AAOS do not paginate and that apps must not rely on those parameters (checked 2026-12-18), so the lists are capped by the snapshot writer instead.
- **Extras**: completion status and percentage (percentage only for partly played books), download status, content style hints on folders (list everywhere, grid for the children of Recently Added, series and author folders). Artwork uri is `content://<applicationId>.covers/<percent-encoded bookId>` for every book; `CoverProvider` (A3b) serves it. Folders have no art.
- **Offline policy**: nothing disappears when the network is gone. Every book stays listed with `STATUS_NOT_DOWNLOADED` or `STATUS_DOWNLOADED`; the root hint EXTRA_OFFLINE gives Downloads only. Selecting a non-downloaded book while the device has no active network (`ConnectivityManager.getActiveNetwork() == null`, needs `ACCESS_NETWORK_STATE`, added to the manifest) is refused with "This audiobook is not downloaded and there is no connection." The empty voice query offline picks a downloaded book. Browse itself never waits for the network.
- **Errors for the car** (`SessionError` on the library result, plus a non-fatal `sendError` on play requests): signed out (no `server/username` in `core-session.ini`, which `Session::logout` removes; checked in Java so a stale snapshot of a signed-out user is never shown): `ERROR_SESSION_AUTHENTICATION_EXPIRED`, "Sign in to Oriel on your phone. Only look at your phone when it is safe to do so."; snapshot missing or corrupt while signed in: waits up to 6 s for the core to write it, then `ERROR_SESSION_SETUP_REQUIRED` "Your library is not loaded yet..."; no match: "No audiobook found for \"X\"."; nothing to play: "There is nothing to play yet. Choose an audiobook."
- **Voice** (`onAddMediaItems`, which Media3 also uses for set): a media id of a book plays that book; a folder id plays its first unfinished book; a search query goes to `CoreBridge.search` (the core's `LibraryCatalog::search` with `format:audio` appended, run on the core thread with a blocking queued call, 5 fields per hit) after waiting up to 3 s for the core, else to a title and author ranking over the snapshot with the same score scale (exact 1000, prefix 800, words 600, contains 500, author 400, spread 100). Top hit wins; the ranking itself already puts in-progress and unfinished books first among equal scores, so a series or author query lands on the right volume. Limits of the fallback: no series, narrator or structured extras (`EXTRA_MEDIA_*` are not read yet). Empty query: the last played book, else the head of Continue Listening, else the "nothing to play" message; the Assistant docs say an empty query must start audio immediately, which this does. The pick is loaded with `CoreBridge.loadBook(id, play=true)`, which calls `abp::android::loadBook` on the core thread.
- **Resumption** (`onPlaybackResumption(isForPlayback)`): works from `CoreHost.lastPlayed` (lastplayed.json, audio-positions.json), no Qt needed. With `isForPlayback` true the core loads and plays the book once the core is ready (waits up to 3 s; if the core is later, the A2 pending-play and park-last-book paths cover it); with false it only returns the item so notifications can be restored, never audio.
- **Validation**: `ControllerInfo` package must be this app, `com.google.android.projection.gearhead` (also `isAutoCompanionController`), `com.google.android.googlequicksearchbox`, `com.google.android.carassistant` (both names are in the current Assistant guide), `com.android.systemui`, `com.android.bluetooth`, `android`, or uid 1000. Debug builds also accept `org.oriel.*` harnesses, the Media Controller Test and any trusted controller. Signature checks are not done: Android supplies the package name from the caller's uid, and the tree holds only the user's own titles.
- **Found on the phone (2026-12-18)**: (1) Media3 1.11's default `onConnect` result gave controllers an empty player command set against `BookPlayer`, so a car's play, play-from-media-id and play-from-search were dropped before `onAddMediaItems` ("Calling play() omitted due to COMMAND_PLAY_PAUSE not being available" in the log). `LibraryCallback.onConnect` now accepts with all player commands and the default session and library commands; access is decided per call. (2) `onPlaybackResumption` is only asked for a play request on an EMPTY playlist, so `BookPlayer` must keep an empty playlist when nothing is loaded (a placeholder item was tried and removed). (3) `abp::android::loadBook` never played a book that was already loaded (no `hasBookChanged`): it now plays it in place.
- **Verified on the phone** (Samsung S26 Ultra, Android 17, the owner's real 185-book library, debug build): framework `MediaBrowser` walk of all four tabs and the library levels (22 checks pass, first answer 2 to 61 ms, no core needed beyond the snapshot), root hints offline, recent and limit 2, `getItem`, unknown parent is an error; Media3 `MediaBrowser`: search "pratchett" (found Good Omens by author through the core), "zzzzqq" (0 results), play from media id, play from search with a query and with an empty query, a refused query ("No audiobook found") and a refused folder id each logged by `LibraryCallback`, and `onPlaybackResumption` after `stop` returned the last book (Bossypants) and loaded it. Not proven end to end: audio actually starting after a resumption (another agent was using the same core with its offline switch on, the core reported "Cannot reach server"), the signed-out message (seen once on the phone, error text confirmed in the session state), real Android Auto and Assistant callers, the offline policy with real airplane mode, `notifyChildrenChanged` after a snapshot rewrite, and the snapshot fallback search while the core boots (unit tested only).
- **Hook added in A3b's `BookPlayer`**: `COMMAND_SET_MEDIA_ITEM`, `COMMAND_CHANGE_MEDIA_ITEMS` and `COMMAND_PREPARE` are advertised with no-op `handleSetMediaItems` and `handlePrepare`; without them Media3 refuses a car's play-from-media-id before the callback runs. The core does the real work (`loadBook`).

## 17. Assumptions and unverified points

- Qt ends the process, or the Qt app, when the activity is destroyed (memory of Qt's Android activity code; spike question 1). A Qt core can run headless in a service process without an Activity (Qt's Android services page describes services with their own Qt instance; not tried for a networked, timer-driven core; spike questions 7 and 8). Qt Remote Objects building for Android is not checked.
- Qt's own networking is not subject to Android's cleartext policy (inferred from how Qt networking works; the manifest flag is set anyway for ExoPlayer).
- Media-session notifications are exempt from the Android 13 notification permission; `dataSync` services are limited to about 6 hours a day on Android 15 and later; All from memory. (Android Auto's source rule is no longer from memory: it was read in section 16.9, and the Play-installed default plus the unknown-sources option are confirmed.)
- Media3 class and method names are from memory of the library's reference, not re-fetched; Media3 1.10 as the current version is from a March 2026 announcement.
- `SafeArea` (Qt 6.9) and the `Accessible` announce call (Qt 6.8) exist as described.
- Audiobookshelf's refresh-token auth and local-session sync endpoint (memory; verify in A1).
- Size and effort numbers are estimates; the 62 to 97 day total is judged, with the headless and Auto parts the least certain.
- Section 16.11 lists what was verified for Android Auto and what was not.
- The maintainer has an Android phone on Android 9 or later for the device checklist (stated in `docs/mobile-plan.md`).

Sources checked on 2026-12-18 (Android Auto sources are listed in section 16.12): Qt 6.12 pages for Android (`doc.qt.io/qt-6/android.html`), Android services, the Android manifest configuration, Qt Multimedia overview, `QMediaPlayer`, Qt TextToSpeech engines; QTBUG-134659 (search summary of the ticket); Android's "Background audio hardening" page for Android 17; Android for Cars media pages; Play's target API requirement page (search summary); the Media3 1.10 announcement (search summary).
