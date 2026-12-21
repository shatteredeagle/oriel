# Oriel

[![ci](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml) [![android](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml)

Oriel is a free, MIT-licensed desktop client for [Audiobookshelf](https://www.audiobookshelf.org) servers. It is written in C++ with Qt 6 and QML, uses the system style, follows the system light and dark setting, and has no web view and no Electron.

Oriel is an unofficial community project. It is not affiliated with, endorsed by or sponsored by the Audiobookshelf project or its authors. "Audiobookshelf" is used only to say which server Oriel talks to (see [docs/brand.md](docs/brand.md)).

## Status

Alpha. Nothing has been released yet; the version in the tree is 0.2.0 (not yet tagged).

| Platform | State |
|---|---|
| Linux | Builds, passes its test suite, and has been run against a real server (API-key sign-in). |
| macOS (Apple Silicon) | Builds and passes its test suite; a dmg can be produced and starts. Media keys and Control Center have not been tried by hand. |
| Windows | Never built or run. The code (SMTC media controls, NSIS installer, PowerShell build script) was written without a Windows machine. |
| Mobile | Not available. There is a plan in [docs/mobile-plan.md](docs/mobile-plan.md), nothing more. |

There are no signed or notarized builds on any platform. macOS and Windows will warn on first launch.

The full list of unverified behaviour and known limits is in [docs/known-gaps.md](docs/known-gaps.md). Read it before relying on Oriel for something you care about.

## What it does

- Sign in with server address, username and password. The token is stored in the OS keychain.
- Browse a library as grid or list with covers, sort and filter, plus Authors and Series pages, Continue Listening, search, and a switcher for servers with several libraries.
- Play with chapters, speed control, skip back and forward, a sleep timer and bookmarks (add, rename, delete).
- Keyboard shortcuts for playback and navigation (listed in Settings), OS media keys and now-playing info (MPRIS on Linux, Now Playing on macOS).
- Sync listening progress to the server every 15 seconds and on pause, seek and quit, and resume where the server says you left off.
- Download books for offline playback. This has only been tested against a mock file server, not a real Audiobookshelf server.
- Read along (optional): with a [BookBridge](docs/ebook-reader.md) server configured in Settings, books that have an EPUB get an in-app reader that turns the page and highlights the sentence as the audiobook plays. Native Qt rich text, no web view. Untested with real audio on a device so far.
- Portable mode: put a file named `oriel.portable` next to the executable and settings stay in `oriel-data/` beside it.

Not in scope for now: managing the server (users, libraries, metadata editing), podcasts.

Things that have not been verified against a real server: password sign-in (only an API key has been used), restoring a session from the real OS keychain, self-signed certificates, downloads, multi-library switching. Details in [docs/known-gaps.md](docs/known-gaps.md).

## Screenshots

TODO: add screenshots here once the re-rendered images in `mockups/` are final. Candidates, by file name (these are renders from mock data, not a real library):

- `mockups/library-grid-light.png`, `mockups/library-grid-dark.png`
- `mockups/library-list-light.png`
- `mockups/now-playing-light.png`, `mockups/now-playing-dark.png`
- `mockups/series-light.png`
- `mockups/downloads-light.png`
- `mockups/settings-dark.png`
- `mockups/login-dark.png`
- `mockups/small-window-narrow.png`

## Install

There are no releases yet. When there are, they will be on the GitHub releases page: an AppImage for Linux, a dmg for macOS (Apple Silicon only), and an installer plus a portable zip for Windows. All will be unsigned at first. macOS: right-click the app and choose Open, or run `xattr -dr com.apple.quarantine oriel.app`. Windows: SmartScreen, More info, Run anyway.

Until then, build from source.

## Build from source

Requirements for every platform: Qt 6.5 or newer (Core, Gui, Network, Qml, Quick, QuickControls2, Multimedia, plus Test for the tests), CMake 3.21+, Ninja, a C++17 compiler and [QtKeychain](https://github.com/frankosterfeld/qtkeychain) built for Qt 6.

Linux (Arch: `qt6-base qt6-declarative qt6-multimedia qtkeychain-qt6 cmake ninja`; Debian and Ubuntu package names vary by release, look for the Qt 6 build of qtkeychain, for example `qt6keychain-dev`):

    cmake --preset dev
    cmake --build --preset dev
    ctest --preset dev
    build/dev/oriel

macOS (Homebrew):

    brew install qt cmake ninja qtkeychain ffmpeg
    cmake -S . -B build/mac -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/opt/homebrew
    cmake --build build/mac
    cd build/mac && ctest --output-on-failure

`ffmpeg` is only needed by the audio tests. The macOS tests need a logged-in desktop session. See [docs/build-macos.md](docs/build-macos.md) for the dmg script and what was verified.

Windows: untested. [docs/build-windows.md](docs/build-windows.md) describes what the script expects (Qt MSVC kit, Visual Studio Build Tools, QtKeychain, optionally NSIS). Expect to fix things.

Packaging and release details: [docs/build.md](docs/build.md).

## Quick start

1. Start Oriel. On the sign-in screen enter your server address, username and password.
2. The address is the one you open in a browser, for example `https://books.example.com`. If you leave out the scheme, Oriel assumes `https://`.
3. If the server sits behind a reverse proxy under a subpath (for example `https://example.com/audiobookshelf`), enter the full address including the subpath. Subpath handling is covered by tests against a mock server but has not been tried against a real proxied server.
4. Plain `http://` works, for example for a server on your home network. Oriel does not warn you when you sign in over plain http, so your password and your token travel unencrypted. Use it only on a network you trust.
5. Self-signed certificates are not supported: there is no option to trust one. Put a certificate your system trusts in front of the server, or use plain http on a trusted LAN.

## Privacy

Oriel talks only to the server address you enter. There is no telemetry, no analytics, no crash reporting, no update check and no other network endpoint in the code. This was checked by searching `src/` and `qml/` for URLs and for every network class in use (`QNetworkAccessManager` in the API client, the download manager and the macOS now-playing artwork loader, all pointed at your server; the only URL literal in the UI is the placeholder text `https://books.example.com`). Your server may of course contact other services on its own; that is outside Oriel.

The access token is stored in the OS keychain (Secret Service or KWallet on Linux, Keychain on macOS, Credential Manager on Windows via QtKeychain). The password is sent to your server to sign in and is not stored. Known limit: stream and cover URLs carry the token as a `?token=` query parameter, as Audiobookshelf's own clients do, so a server or proxy that logs full URLs will log it. See [SECURITY.md](SECURITY.md).

## Documentation

- [docs/known-gaps.md](docs/known-gaps.md): what is unverified or missing
- [docs/build.md](docs/build.md), [docs/build-macos.md](docs/build-macos.md), [docs/build-windows.md](docs/build-windows.md): building and packaging
- [docs/design.md](docs/design.md), [SPEC.md](SPEC.md): design notes and spec
- [docs/api-notes.md](docs/api-notes.md): the Audiobookshelf API as Oriel uses it
- [docs/brand.md](docs/brand.md), [docs/naming-checks.md](docs/naming-checks.md): naming and trademark notes
- [CONTRIBUTING.md](CONTRIBUTING.md), [SECURITY.md](SECURITY.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), [CHANGELOG.md](CHANGELOG.md)

## Licence

MIT, see [LICENSE](LICENSE). Third-party licences are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md). Qt is used under the LGPL.
