# Oriel

[![ci](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml) [![android](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml)

Oriel is a free, MIT-licensed native client for [Audiobookshelf](https://www.audiobookshelf.org) servers, for the desktop (Linux, macOS, Windows) and Android phones. It is written in C++ with Qt 6 and QML, uses the system style, follows the system light and dark setting, and has no web view and no Electron.

Oriel is an unofficial community project. It is not affiliated with, endorsed by or sponsored by the Audiobookshelf project or its authors. "Audiobookshelf" is used only to say which server Oriel talks to (see [docs/brand.md](docs/brand.md)).

## Status

Alpha. Nothing has been released yet; the version in the tree is 0.2.0 (not yet tagged).

| Platform | State |
|---|---|
| Linux | Builds, passes its test suite, and has been run against a real server (API-key sign-in). |
| macOS (Apple Silicon) | Builds and passes its test suite; a dmg can be produced and starts. Media keys and Control Center have not been tried by hand. |
| Windows | Builds in CI (a build that is reported but not blocking) and a zip and installer are produced; whether the current tree passes all tests there has not been checked, and nobody has run the app on a Windows machine by hand. Treat it as experimental. |
| Android | Phone and tablet app with a headless Media3 playback service, offline downloads and Android Auto; runs on the maintainer's phone and in an emulator. Not on Google Play yet (see [docs/play/](docs/play/)). |
| iOS | Builds for the simulator only; not usable yet. The licensing question for the App Store is open ([docs/licensing.md](docs/licensing.md)). |

Signing: the CI release workflow produces an unsigned macOS dmg and an unsigned Windows build, and signs the Android APK with the project's upload key when that secret is configured, otherwise with a throw-away key. The maintainer builds the Developer ID signed macOS app by hand ([docs/releasing.md](docs/releasing.md)); whether it is notarized has not been verified here. Treat any build you did not make yourself as unsigned: macOS and Windows will warn on first launch.

The full list of unverified behaviour and known limits is in [docs/known-gaps.md](docs/known-gaps.md). Read it before relying on Oriel for something you care about.

## What it does

- Sign in with server address, username and password. The token is stored in the OS keychain.
- Browse a library as grid or list with covers, sort and filter, plus Authors and Series pages, Continue Listening, search, and a switcher for servers with several libraries.
- Play with chapters, speed control, skip back and forward, a sleep timer and bookmarks (add, rename, delete).
- Keyboard shortcuts for playback and navigation (listed in Settings), OS media keys and now-playing info (MPRIS on Linux, Now Playing on macOS).
- Sync listening progress to the server every 15 seconds and on pause, seek and quit, and resume where the server says you left off.
- Download books for offline playback. Failed downloads retry with a back-off. Not yet verified against a real Audiobookshelf server beyond the maintainer's phone.
- Read ebooks (EPUB) in the in-app reader, with bookmarks, highlights and text-to-speech. No extra server is needed for reading. Mark a book as finished or not finished from its menu.
- Read along (optional): with a [BookBridge](docs/ebook-reader.md) server configured in Settings, books that have an EPUB also turn the page and highlight the sentence as the audiobook plays, and Oriel can continue between listening and reading. Native Qt rich text, no web view. Untested with real audio on a device so far.
- Connect through an Oriel gateway ([docs/remote-access.md](docs/remote-access.md)) when the server sits behind one: the owner approves the device, no gateway password is stored on it.
- Portable mode: put a file named `oriel.portable` next to the executable and settings stay in `oriel-data/` beside it.

Not in scope for now: managing the server (users, libraries, metadata editing), podcasts.

Things that have not been verified against a real server: password sign-in (only an API key has been used), restoring a session from the real OS keychain, self-signed certificates, downloads, multi-library switching. Details in [docs/known-gaps.md](docs/known-gaps.md).

## Screenshots

Renders from mock data (not a real library); see the files in `mockups/`:

- `mockups/library-grid-light.png`, `mockups/library-grid-dark.png`
- `mockups/library-list-light.png`
- `mockups/now-playing-light.png`, `mockups/now-playing-dark.png`
- `mockups/series-light.png`
- `mockups/downloads-light.png`
- `mockups/settings-dark.png`
- `mockups/login-dark.png`
- `mockups/small-window-narrow.png`

## Install

There are no releases yet. When there are, they will be on the GitHub releases page: an AppImage for Linux, a dmg for macOS (Apple Silicon only), and an APK for Android. The Windows installer and portable zip are attached to a release only when the experimental Windows job of that release worked; the release notes say so. [docs/releasing.md](docs/releasing.md) lists which files each release has. The CI builds are unsigned or test-signed (see Status). macOS: right-click the app and choose Open, or run `xattr -dr com.apple.quarantine oriel.app`. Windows: SmartScreen, More info, Run anyway.

Until then, build from source.

## Build from source

Requirements for every platform: Qt 6.10 or newer (the tested versions are 6.10.3 and 6.12.1; Core, Gui, Network, Qml, Quick, QuickControls2, Multimedia, WebSockets, TextToSpeech, plus Test for the tests), CMake 3.21 or newer, Ninja, a C++17 compiler and [QtKeychain](https://github.com/frankosterfeld/qtkeychain) built for Qt 6.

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

Windows: built and packaged in CI, never run by hand. [docs/build-windows.md](docs/build-windows.md) describes what the script expects (Qt MSVC kit, Visual Studio Build Tools, QtKeychain, optionally NSIS). Expect to fix things.

Packaging and release details: [docs/build.md](docs/build.md).

## Quick start

1. Start Oriel. On the phone, sign-in is three short steps with a step indicator and Back: (1) enter the server address and tap Continue, Oriel checks it and says what it found; (2) a direct server shows "Connected to <host>", a server behind an Oriel gateway shows a pairing code to give its owner; (3) enter your username and password. The desktop app has one sign-in form with the same fields.
2. The address is the one you open in a browser, for example `https://books.example.com`. The scheme is optional: an address typed without one is accepted as `https://` and the normalised address is shown back before you sign in.
3. If the server sits behind a reverse proxy under a subpath (for example `https://example.com/audiobookshelf`), enter the full address including the subpath. Subpath handling is covered by tests against a mock server but has not been tried against a real proxied server.
4. Plain `http://` works, for example for a server on your home network. Your password and your token then travel unencrypted, so use it only on a network you trust. Both the phone and the desktop sign-in forms show a warning under the address when it starts with `http://`.
5. Self-signed certificates are not supported: there is no option to trust one. Put a certificate your system trusts in front of the server, or use plain http on a trusted LAN.
6. If the address belongs to a server behind an Oriel gateway ([docs/remote-access.md](docs/remote-access.md)), the phone shows the code and the key fingerprint in step 2 (with Copy and Share) and waits. The server's owner approves the device once; Continue then leads to the sign-in. On the desktop, Sign In starts the request and signs in by itself after the approval.
7. In the library, a click selects a book on the desktop. Double-click it, press Return, or right-click and choose Listen to open it. On the phone a tap opens it. Downloads are in the Downloads page (sidebar on the desktop, tab on the phone); right-click a book (long press on the phone) and choose Download.

## Privacy

Oriel talks only to addresses you enter: your Audiobookshelf server, and, if you set them up, an Oriel gateway ([docs/remote-access.md](docs/remote-access.md): pairing and session requests, and then your server traffic goes through it) and a [BookBridge](docs/ebook-reader.md) ebook sync server (Settings). With the older Cloudflare Access option the Access headers go to those same hosts. There is no telemetry, no analytics and no crash reporting. There is exactly one built-in endpoint: the update check ([docs/updates.md](docs/updates.md)) asks `api.github.com` for the latest release of Oriel once per start (at most every six hours), and only when you press Update does it download from `github.com` and GitHub's release download hosts. It sends nothing but the request itself (a plain GET with the user agent `Oriel/<version>`, no account, no token, no identifier), it can be switched off in Settings, Updates ("Check for updates on start"), and a copy installed from Google Play does not use it at all. This was checked by searching `src/` and `qml/` for URLs and for every network class in use (all pointed at one of the addresses above or at that update check; the URL literals in the UI are placeholder texts such as `https://books.example.com`). Your server, gateway or BookBridge may of course contact other services on its own; that is outside Oriel.

The access token is stored in the OS keychain (Secret Service or KWallet on Linux, Keychain on macOS, Credential Manager on Windows via QtKeychain; the Android Keystore-backed store on the phone). The password is sent to your server to sign in and is not stored. Known limit: stream and cover URLs carry the token as a `?token=` query parameter, as Audiobookshelf's own clients do, so a server or proxy that logs full URLs will log it. See [SECURITY.md](SECURITY.md).

## Documentation

- [docs/known-gaps.md](docs/known-gaps.md): what is unverified or missing
- [docs/build.md](docs/build.md), [docs/build-macos.md](docs/build-macos.md), [docs/build-windows.md](docs/build-windows.md): building and packaging
- [docs/design.md](docs/design.md), [SPEC.md](SPEC.md): design notes and spec
- [docs/api-notes.md](docs/api-notes.md): the Audiobookshelf API as Oriel uses it
- [docs/updates.md](docs/updates.md): the update check and in-app update, per platform
- [docs/brand.md](docs/brand.md), [docs/naming-checks.md](docs/naming-checks.md): naming and trademark notes
- [CONTRIBUTING.md](CONTRIBUTING.md), [SECURITY.md](SECURITY.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md), [CHANGELOG.md](CHANGELOG.md)

## Licence

MIT, see [LICENSE](LICENSE). Third-party licences are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and `LICENSES/` (installed with the Linux, macOS and Windows packages and compiled into the Android app). Qt is used under the LGPL.
