# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project intends to follow [Semantic Versioning](https://semver.org/) once it has releases.

Release tooling (`scripts/release-notes.sh`) looks for a section named after the version, for example `## 0.1.0`. Rename `[Unreleased]` to the version when tagging.

## [Unreleased]

First development state. No release has been made. Linux and macOS (Apple Silicon) build and pass the test suite; Windows has never been built. Builds are unsigned.

### Changed

- The offline listening position is no longer kept in the settings file; it lives in the position queue (an older saved value is still read once).
- The toolbar All / Audiobooks / Ebooks switch is gone (replaced by merged entries and `format:` search tokens). The menu entry "Play" is now "Listen".

### Added

- Sync correctness (Android milestone A1a): audio positions that the server did not accept (listening offline, failed syncs) are queued on disk and uploaded on sign-in, every minute and before the book starts, with the listening time delivered through `POST /api/session/local`. Conflicts are decided against the last server value this device saw, not the shared `lastUpdate` clock, so another device's audio sync no longer supersedes an offline ebook position and a wrong device clock no longer matters (the HTTP `Date` header gives the skew). An expired playback session (404) is reopened without user action, a 401 keeps offline playback and the queue working, and servers that issue short-lived access tokens with refresh tokens (Audiobookshelf 2.26+) are handled by one refresh and retry. Verified live against Audiobookshelf 2.39.0 (`tests/api/tst_audio_live.cpp`).
- The library is kept on disk (`catalog.json` next to the downloads) and shown at start before the server answers, so the list is there offline. Refreshing replaces it atomically. The file holds titles, authors, series, progress and ids, never the access token.
- Library search API for voice and the car: `LibraryCatalog.search(query)` ranks exact title, title prefix, title words, author, series and narrator, ignoring case and accents, and understands `format:` tokens.
- Android groundwork: the app's non-UI parts are now `OrielCore` (usable with no window, no QML), a single-writer rule for audio progress and sign-in, and a browse-tree snapshot writer (`docs/mobile/browse-snapshot.md`). No change to the desktop UI.

- Read Along holds its place in gaps. Where the word map has no points for more than 20 s (the audiobook is not 1:1 with the text) the page and highlight stay put instead of freezing and then jumping, and `ReaderController.audioInGap` tells the UI. After a gap, a jump forward is one page change; a point far behind the held place is believed only when a second point agrees.
- Read Along shows "Audio not in text here — holding your place" in the reader footer while the audio is in a stretch the book text does not cover (intro, music, narrator notes). The reader stays on its page until the audio rejoins the text.
- One library entry per title. An audiobook and the ebook-only item of the same title (same normalized title and primary author, usually in a separate Ebooks library) show as one entry with headphones and book glyphs, Listen / Read / Read Along in the menu, and "Listened 40% · Read 12%" as status. The library switcher gains "All libraries" (the default with two or more libraries). Type `format:ebook` or `format:audio` in the search box to see one format only. Ebook downloads, reading and progress use the ebook item's id.
- Listen to any ebook: a Listen button in the reader (plain ebooks only) reads the book aloud with the system speech engine (Qt TextToSpeech, optional at build time: `ABP_TTS`). It speaks sentence by sentence from the top of the page, highlights the sentence, turns pages and chapters, pauses and resumes with Space, and offers speed, voice and "stop at the end of the chapter". Turning a page by hand stops it.
- Native Qt 6 / QML desktop client for Audiobookshelf servers (unofficial, MIT).
- Sign in with server address, username and password; access token kept in the OS keychain through QtKeychain.
- Library browsing as grid or list with covers, sort and filter, Authors and Series pages, Continue Listening, search, and a library switcher.
- Playback with chapters, speed, skip, sleep timer, bookmarks (add, rename, delete) and keyboard shortcuts.
- Volume control in the transport bar: a speaker button (muted, low, medium and high glyphs) opens a slider popup with a percentage and a mute toggle. Mouse wheel changes it by 5%; `M` mutes, `Ctrl+Up` / `Ctrl+Down` (Cmd on macOS) change it by 5%. The slider follows a perceptual curve, the level and mute state are remembered, the sleep-timer fade scales with it, and the MPRIS `Volume` property is writable.
- Listening progress synced to the server every 15 seconds and on pause, seek and quit; resume from the server position.
- OS media integration: MPRIS on Linux, Now Playing and remote commands on macOS, SMTC on Windows (Windows code never built or run).
- Offline downloads with a cache-size setting (tested against a mock server only).
- Ebook reader (optional, needs a BookBridge server set under Settings, Ebook sync server): Read Along on Now Playing for books that have an EPUB and a ready word map. Native Qt rich-text pages with chapter list, font size, serif or sans, and auto, light, sepia and dark themes. Follow mode turns to the page the narrator is on and highlights the sentence being read (can be turned off); turning pages by hand pauses it, Jump to audio resumes, and Play from here seeks the audiobook to the top of the page. See `docs/ebook-reader.md`.
- Ebooks as first-class items: an Audiobookshelf item that has an ebook and no audio shows in the library as "Ebook", opens in the reader on a double click or Read, and needs no BookBridge server and no audio. The reading position is saved to Audiobookshelf as an EPUB CFI plus a progress fraction (after a short pause on a page, and when the reader closes), so it resumes where you stopped, also on another Oriel. Only EPUB is read; other formats say so. See `docs/ebook-reader.md`.
- Audiobooks that also have an ebook in Audiobookshelf can be read without BookBridge or a word map: Read in the book's context menu, and a Read button on Now Playing for the loaded book. It opens the plain reader (no audio follow, the narration never moves the page). The position goes to Audiobookshelf as `ebookLocation` / `ebookProgress` only; audio progress and the finished flag are left alone. Read Along stays the way to follow the audio and comes back when the plain reader is closed.
- Offline ebooks: Download / Remove Download in the context menu now work for ebook-only items, and an audiobook's ebook has its own Download Ebook entries. The EPUB is stored in the downloads folder, shows on the Downloads page with an ebook mark, and the reader opens the local file when there is one. With the server unreachable the reader still opens and keeps the reading position on disk; it is uploaded when the server is back, unless Audiobookshelf holds a newer position from another device (compared by the server's `lastUpdate`), in which case that one wins.
- Library kind switch (All / Audiobooks / Ebooks) in the toolbar when the library holds both kinds, and an ebook badge on grid covers for items that have an ebook.
- Reader features (EPUB, with or without audio): search in the book (`Ctrl+F`; case-insensitive over every chapter, scanned in short slices so the window never freezes; a results list with chapter and snippet, matches marked on the page, `F3` / `Shift+F3` or the arrows for next and previous); text selection (mouse drag, double click for a word, triple click for a sentence, long press on touch) with `Ctrl+C` and a small Copy / Highlight / Add note bar; links inside the book (jump with a Back button and `Alt+Left`; short non-heading targets such as footnotes open in a popup, with Go to note) and external `http(s)` links that open in the browser only after a confirmation; bookmarks (toolbar button, `Ctrl+B`) and highlights with optional notes, stored locally in `reader/annotations.json` in the app data directory as EPUB CFIs plus a layout-independent offset, so they survive font and window changes. Listed under Contents, in the Bookmarks and Highlights tabs. See `docs/ebook-reader.md`.
- Portable mode (`oriel.portable`), light and dark themes following the system.
- Packaging scripts for AppImage, dmg and Windows installer/zip (only the macOS dmg script has been run).
- Test suites for the EPUB reader (zip and deflate, layout and pagination, sentence splitting, word-map alignment, BookBridge client, reader controller), the API client, models, session, player, audio output, MPRIS, macOS media session, downloads and an end-to-end flow, all against fixtures and mock servers.

### Known limits

See [docs/known-gaps.md](docs/known-gaps.md): password sign-in, real keychain restore, downloads and self-signed TLS are unverified against a real server; offline listening position is not uploaded; no signing or notarization; placeholder icon.
