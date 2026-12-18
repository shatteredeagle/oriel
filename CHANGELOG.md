# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project intends to follow [Semantic Versioning](https://semver.org/) once it has releases.

Release tooling (`scripts/release-notes.sh`) looks for a section named after the version, for example `## 0.1.0`. Rename `[Unreleased]` to the version when tagging.

## [Unreleased]

First development state. No release has been made. Linux and macOS (Apple Silicon) build and pass the test suite; Windows has never been built. Builds are unsigned.

### Added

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
- Reader features (EPUB, with or without audio): search in the book (`Ctrl+F`; case-insensitive over every chapter, scanned in short slices so the window never freezes; a results list with chapter and snippet, matches marked on the page, `F3` / `Shift+F3` or the arrows for next and previous); text selection (mouse drag, double click for a word, triple click for a sentence, long press on touch) with `Ctrl+C` and a small Copy / Highlight / Add note bar; links inside the book (jump with a Back button and `Alt+Left`; short non-heading targets such as footnotes open in a popup, with Go to note) and external `http(s)` links that open in the browser only after a confirmation; bookmarks (toolbar button, `Ctrl+B`) and highlights with optional notes, stored locally in `reader/annotations.json` in the app data directory as EPUB CFIs plus a layout-independent offset, so they survive font and window changes. Listed under Contents, in the Bookmarks and Highlights tabs. See `docs/ebook-reader.md`.
- Portable mode (`oriel.portable`), light and dark themes following the system.
- Packaging scripts for AppImage, dmg and Windows installer/zip (only the macOS dmg script has been run).
- Test suites for the EPUB reader (zip and deflate, layout and pagination, sentence splitting, word-map alignment, BookBridge client, reader controller), the API client, models, session, player, audio output, MPRIS, macOS media session, downloads and an end-to-end flow, all against fixtures and mock servers.

### Known limits

See [docs/known-gaps.md](docs/known-gaps.md): password sign-in, real keychain restore, downloads and self-signed TLS are unverified against a real server; offline listening position is not uploaded; no signing or notarization; placeholder icon.
