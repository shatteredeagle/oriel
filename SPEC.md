# Oriel — native desktop client for Audiobookshelf

Free, open source (MIT), Qt 6 native app for macOS, Windows, Linux. NO webview, NO Electron, NO Tauri.
Audiobookshelf (ABS) is the server; we are a client over its HTTP API. Do not use the word "Audiobookshelf" in the app name.

## Rules for everyone
- Qt 6 (6.12), C++17, CMake. QML for UI, Qt Quick Controls with the platform-appropriate style and `SystemPalette` colours (follow system light/dark). System fonts. Native conventions (sidebar + content, standard transport bar). NO gradient cards, NO glassy "AI dashboard" look, NO emoji icons, no decorative shadows. Reference feel: Apple Books / Music, KDE apps.
- Stay inside YOUR directory (listed per lane). Do not edit other lanes' files. Shared contract is below; if you need a change to it, write it in `docs/contract-requests.md` (append) instead of editing SPEC.md.
- Build load: run builds and tests with `nice -n 19 ionice -c3 ...` and at most `-j2` on shared machines. No long benchmarks. Do NOT depend on a live server. Test against fixtures / a local mock HTTP server. A live test may exist but must be skipped unless env `ABP_LIVE_URL` and `ABP_LIVE_TOKEN_FILE` are set. NEVER print or log a token; never commit one.
- Namespace `abp`. No network calls except to the user-configured server URL.
- Keep code small and readable. Real tests (QtTest) for logic. No placeholder TODO stubs presented as done.

## Contract (C++ types exposed to QML)
Library list model `abp::LibraryModel` (QAbstractListModel), roles:
  bookId(string) title author narrator series(string, may be "") durationSec(double) coverUrl(url) progress(0..1) isFinished(bool) addedAt(int)
Player controller `abp::PlayerController` (QObject, QML singleton-ish), properties (NOTIFY):
  hasBook(bool) title author narrator coverUrl chapterTitle chapterIndex(int) chapterCount(int) positionSec(double) durationSec(double) chapterStartSec chapterEndSec rate(double) volume(double 0..1, read/write, linear slider position) muted(bool, read/write) playing(bool) buffering(bool) sleepRemainingSec(int, 0=off)
  invokables: loadBook(bookId) togglePlay() play() pause() seek(sec) skip(sec) setRate(r) setVolume(v) setMuted(m) toggleMute() nextChapter() prevChapter() seekToChapter(i) startSleep(minutes) startSleepEndOfChapter() cancelSleep()
  chapters: `abp::ChapterModel` roles title startSec endSec index
Session/auth `abp::Session` (QObject): serverUrl, username, loggedIn, error, busy; invokables login(url,user,pass) logout(); restore() from OS keychain (QtKeychain) falling back to nothing (never plain text).
API layer `abp::AbsClient` (no UI deps): async, signal-based. Endpoints used: POST /login, GET /ping, GET /api/libraries, GET /api/libraries/{id}/items, GET /api/items/{id}?expanded=1, GET /api/items/{id}/cover, POST /api/items/{id}/play (playback session), POST /api/session/{id}/sync, POST /api/session/{id}/close, GET /api/me (progress). Auth: `Authorization: Bearer <token>`. Stream URLs from the play response are relative to the server; add the token as the ABS docs describe.
Progress sync: while playing, sync every 15 s and on pause/seek/close with {currentTime, timeListened}. This is what lets BookBridge pair audio and ebook positions, so it must be correct.

## Lanes and directories
- api: src/api/**, tests/api/**, fixtures/** (add fixture JSON), docs/api-notes.md
- audio: src/audio/**, tests/audio/**
- ui: qml/**, mockups/** (PNG renders), docs/design.md
- build: CMakeLists.txt, CMakePresets.json, packaging/**, .github/**, src/app/** (main.cpp wiring only), docs/build.md, LICENSE, README.md
- identity: docs/name-candidates.md only
