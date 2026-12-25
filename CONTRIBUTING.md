# Contributing to Oriel

Thanks for helping. Oriel is a small alpha project, so the process is light. By taking part you agree to the [Code of Conduct](CODE_OF_CONDUCT.md). Contributions are licensed under the MIT licence of the project.

## Build

You need Qt 6.10 or newer (the tested versions are 6.10.3 and 6.12.1), CMake 3.21 or newer, Ninja, a C++17 compiler and QtKeychain for Qt 6. Per-platform steps are in the [README](README.md) and in [docs/build.md](docs/build.md), [docs/build-macos.md](docs/build-macos.md), [docs/build-windows.md](docs/build-windows.md).

    cmake --preset dev
    cmake --build --preset dev
    build/dev/oriel

The `dev` preset is a Debug build with tests. Other presets: `ci` (Release with tests), `release` (Release, no tests), `macos-release`.

## Tests

    ctest --preset dev

The suites are QtTest programs registered with ctest (about 55 entries; `ctest -N` lists them): `api_*` (client, models, session, gateway, against a mock server), `reader_*` (EPUB reader), `core_*` (the core process, headless and its host), `remote_contract` (the UI and core IPC), `tst_player` and `tst_qtoutput` and `tst_mpris` (audio), `downloads_*`, `qa_*`, and `e2e`. The preset runs them with `QT_QPA_PLATFORM=offscreen`; on macOS the audio tests use `cocoa` and need a logged-in desktop session. Some audio tests generate fixtures with `ffmpeg` and `ffprobe`, which must be on `PATH`. None of this needs an Audiobookshelf server.

UI tests that run on mock data: `mockups/tests/run.sh` (needs `qmltestrunner`).

### Live tests (optional, throwaway servers only)

Nine live tests (the API, downloads, audio, ebook, sync and gateway ones; `docs/testing.md` lists them) are skipped unless environment variables are set. The two used most:

- `ABP_LIVE_URL`: server address.
- `ABP_LIVE_TOKEN_FILE`: path to a file containing only an API token. It is read into memory and never printed.
- `ABP_LIVE_LIBRARY` or `ABP_LIVE_BOOK` (downloads test only): a library id, or a book id to download from.

The API live test opens listening sessions, syncs and closes them, and adds and removes bookmarks and progress entries. It tries to clean up after itself, but it WRITES to the account it signs in as. Run it only against a throwaway server or a throwaway account, never against a library whose listening history you care about. The downloads live test downloads about 200 KB of one track and deletes it. Never paste a token into an issue, a log or a commit.

## Code style

There is no formatter config in the repo, so match the surrounding code:

- C++17, Qt idioms: signals and slots, `QObject` parents for lifetime, `QStringLiteral` for literals, `qsTr` in QML for user-visible text.
- 4-space indent, braces on the same line for control flow and on their own line for function definitions, `m_` prefix for members.
- File names are lower snake case (`abs_client.cpp`). Classes are `PascalCase`.
- The C++ namespace is `abp` on purpose. It is the working name the project started with and is kept, together with the `abp_*` CMake targets, the `ABP_*` macros and the `Abp` QML import URI, to avoid pointless churn. Do not rename it in a drive-by change. The product, executable and app QML module are Oriel / `oriel` / `OrielUi`.
- Layers: `src/api` (server client, models, session), `src/audio` (player, output, OS media sessions), `src/downloads`, `src/app` (wiring only), `qml/` (UI). Logic belongs in the first four; QML should stay presentation. Keep `qml/mock` working so UI changes can be tried without a server.
- Never log or display a token, a password or a URL containing `?token=`.
- Keep the native look: system style, system colours, no custom chrome.

## Adding a platform media session

OS media keys and now-playing integration are one small interface. See the header comment in `src/audio/platform/mediasession.h`.

1. Subclass `IPlatformMediaSession` in `src/audio/platform/<os>/`. Implement `start()`, `updateMetadata()`, `updatePlayback()`, `updatePosition()`, `notifySeeked()` and `setCapabilities()`, and emit the request signals (`playRequested`, `seekRequested`, and so on) when the OS asks. Only expose artwork URLs that are safe to hand to other apps (no token).
2. Add the source files to `abp_audio` in `src/audio/CMakeLists.txt` inside the matching `if(...)` block, with a compile definition such as `ABP_HAVE_<NAME>`.
3. Return the new class from `createPlatformMediaSession()` in `mediasession_factory.cpp`.
4. Add a test next to `tests/audio/tst_mpris.cpp` or `tst_macmediasession.mm`. `MediaSessionBridge` already wires any implementation to the `PlayerController`.

The Linux (MPRIS), macOS and Windows (SMTC) sessions are the examples. The Windows build is compiled and packaged in CI but has never been run by hand.

## What a good pull request looks like

- One change per PR, with a description of what and why. Link the issue if there is one.
- It builds and `ctest --preset dev` passes. Add or update a test for behaviour you change. Bug fixes should come with a test that fails without the fix.
- It says which platform you tested on. Do not claim a platform you did not run. If you could not test something, say so.
- UI changes include a screenshot in light and dark if you can.
- No new network endpoints, no telemetry, no new dependencies without discussion. Oriel talks only to addresses the user enters: their Audiobookshelf server and, if the user sets them up, a gateway and a BookBridge server (see the Privacy section of the README). A new dependency must have a licence compatible with MIT distribution and must be added to `THIRD-PARTY-NOTICES.md`.
- Small, readable diffs. No unrelated reformatting.
- User-facing changes get a line under Unreleased in [CHANGELOG.md](CHANGELOG.md).

## Reporting bugs and security issues

Use the issue templates for bugs and feature requests. For security problems, do not open a public issue; follow [SECURITY.md](SECURITY.md).
