<div align="center">

<img src="docs/images/oriel-icon.png" alt="Oriel logo" width="96" height="96">

# Oriel

**A free, native Audiobookshelf client for desktop and Android.**

Qt 6 and QML. No web view, no Electron, no telemetry.

[![CI](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/ci.yml)
[![Android](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml/badge.svg?branch=master)](https://github.com/shatteredeagle/oriel/actions/workflows/android.yml)
[![Release](https://img.shields.io/github/v/release/shatteredeagle/oriel?include_prereleases&sort=semver)](https://github.com/shatteredeagle/oriel/releases)
[![License: MIT](https://img.shields.io/github/license/shatteredeagle/oriel)](LICENSE)
![Platforms](https://img.shields.io/badge/platforms-Linux%20%7C%20macOS%20%7C%20Windows%20%7C%20Android-blue)

[Download](#download) · [Quick start](#quick-start) · [Build from source](#build-from-source) · [Docs](#documentation) · [Changelog](CHANGELOG.md)

</div>

<br>

<div align="center">

<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/desktop-library-grid-dark.png"><img src="docs/images/desktop-library-grid-light.png" alt="Oriel library on the desktop, grid view (mock data)" width="820"></picture>

</div>

Oriel is a free, MIT-licensed native client for [Audiobookshelf](https://www.audiobookshelf.org) servers, for the desktop (Linux, macOS, Windows) and Android phones. It is written in C++ with Qt 6 and QML, uses the system style, follows the system light and dark setting, and has no web view and no Electron.

> [!NOTE]
> Oriel is an unofficial community project. It is not affiliated with, endorsed by or sponsored by the Audiobookshelf project or its authors. "Audiobookshelf" is used only to say which server Oriel talks to (see [docs/brand.md](docs/brand.md)).

## Why Oriel

- **Native.** One C++/Qt 6 codebase for desktop and Android, with the system style and system light/dark setting.
- **Private.** No telemetry, no analytics, no crash reporting. It talks only to addresses you enter, plus one update check you can switch off ([details](#privacy-and-security)).
- **Listen and read.** Audiobooks with chapters, bookmarks and a sleep timer, plus an in-app EPUB reader, with optional read-along.
- **Offline.** Download books for offline playback; progress syncs back to your server.
- **Works behind a gateway.** Optional Oriel gateway for remote access without storing a gateway password on the device.

## Screenshots

Renders from mock data (not a real library). More in [`mockups/`](mockups/).

<div align="center">

<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/desktop-now-playing-dark.png"><img src="docs/images/desktop-now-playing-light.png" alt="Now playing on the desktop" width="400"></picture>
<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/desktop-series-dark.png"><img src="docs/images/desktop-series-light.png" alt="Series page on the desktop" width="400"></picture>

<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/phone-shell-library-dark.png"><img src="docs/images/phone-shell-library-light.png" alt="Library on the phone" width="190"></picture>
<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/phone-nowplaying-dark.png"><img src="docs/images/phone-nowplaying-light.png" alt="Now playing on the phone" width="190"></picture>
<picture><source media="(prefers-color-scheme: dark)" srcset="docs/images/phone-reader-page-dark.png"><img src="docs/images/phone-reader-page-light.png" alt="EPUB reader on the phone" width="190"></picture>

</div>

<details>
<summary>All renders in mockups/</summary>

- `mockups/library-grid-light.png`, `mockups/library-grid-dark.png`
- `mockups/library-list-light.png`
- `mockups/now-playing-light.png`, `mockups/now-playing-dark.png`
- `mockups/series-light.png`
- `mockups/downloads-light.png`
- `mockups/settings-dark.png`
- `mockups/login-dark.png`
- `mockups/small-window-narrow.png`

</details>

## Features

| Area | What you get |
|---|---|
| Sign-in | Server address, username and password; the token is stored in the OS keychain. |
| Library | Grid or list with covers, sort and filter, Authors and Series pages, Continue Listening, search, and a switcher for servers with several libraries. |
| Playback | Chapters, speed control, skip back and forward, a sleep timer, and bookmarks (add, rename, delete). |
| Desktop integration | Keyboard shortcuts for playback and navigation (listed in Settings), OS media keys and now-playing info (MPRIS on Linux, Now Playing on macOS). |
| Sync | Listening progress goes to the server every 15 seconds and on pause, seek and quit; Oriel resumes where the server says you left off. |
| Offline | Download books for offline playback. Failed downloads retry with a back-off. Not yet verified against a real Audiobookshelf server beyond the maintainer's phone. |
| Ebooks | Read EPUBs in the in-app reader, with bookmarks, highlights and text-to-speech. No extra server is needed for reading. Mark a book as finished or not finished from its menu. |
| Read along (optional) | With a [BookBridge](docs/ebook-reader.md) server configured in Settings, books that have an EPUB also turn the page and highlight the sentence as the audiobook plays, and Oriel can continue between listening and reading. Native Qt rich text, no web view. Untested with real audio on a device so far. |
| Remote access | Connect through an Oriel gateway ([docs/remote-access.md](docs/remote-access.md)) when the server sits behind one: the owner approves the device, no gateway password is stored on it. |
| Portable mode | Put a file named `oriel.portable` next to the executable and settings stay in `oriel-data/` beside it. |

Not in scope for now: managing the server (users, libraries, metadata editing), podcasts.

Things that have not been verified against a real server: password sign-in (only an API key has been used), restoring a session from the real OS keychain, self-signed certificates, downloads, multi-library switching. Details in [docs/known-gaps.md](docs/known-gaps.md).

## Download

Oriel is alpha; the version in the tree is 0.2.2. Get files from the [GitHub releases page](https://github.com/shatteredeagle/oriel/releases). [docs/releasing.md](docs/releasing.md) lists which files each release has.

| Platform | File | State |
|---|---|---|
| Android | `.apk` | Phone and tablet app with a headless Media3 playback service, offline downloads and Android Auto; runs on the maintainer's phone and in an emulator. Not on Google Play yet (see [docs/play/](docs/play/)). |
| macOS (Apple Silicon) | `.dmg` | Builds and passes its test suite; a dmg can be produced and starts. Media keys and Control Center have not been tried by hand. |
| Linux | `.AppImage` | Builds, passes its test suite, and has been run against a real server (API-key sign-in). |
| Windows (experimental) | setup `.exe` and portable `.zip` | Builds in CI (a build that is reported but not blocking); whether the current tree passes all tests there has not been checked, and nobody has run the app on a Windows machine by hand. Attached to a release only when the experimental Windows job of that release worked; the release notes say so. |
| iOS | none | Builds for the simulator only; not usable yet. The licensing question for the App Store is open ([docs/licensing.md](docs/licensing.md)). |

> [!IMPORTANT]
> Signing: the CI release workflow currently produces an unsigned (ad-hoc signed) macOS dmg and an unsigned Windows build, and signs the Android APK with the project's upload key when that secret is configured, otherwise with a throw-away key. From the next release the macOS dmg will be signed and notarized, but only if the release workflow's signing secrets exist; otherwise it stays unsigned. The maintainer builds the Developer ID signed macOS app by hand ([docs/releasing.md](docs/releasing.md)); whether it is notarized has not been verified here. Treat any build you did not make yourself as unsigned: macOS and Windows will warn on first launch.
>
> - macOS (unsigned build): right-click the app and choose Open, or run `xattr -dr com.apple.quarantine oriel.app`.
> - Windows: SmartScreen, More info, Run anyway.

The full list of unverified behaviour and known limits is in [docs/known-gaps.md](docs/known-gaps.md). Read it before relying on Oriel for something you care about. Prefer to build it yourself? See [Build from source](#build-from-source).

## Quick start

<!-- quick-start:begin -->
1. Start Oriel. On the phone, sign-in is three short steps with a step indicator and Back: (1) enter the server address and tap Continue, Oriel checks it and says what it found; (2) a direct server shows "Connected to <host>", a server behind an Oriel gateway shows a pairing code to give its owner; (3) enter your username and password. The desktop app has one sign-in form with the same fields.
2. The address is the one you open in a browser, for example `https://books.example.com`. The scheme is optional: an address typed without one is accepted as `https://` and the normalised address is shown back before you sign in.
3. If the server sits behind a reverse proxy under a subpath (for example `https://example.com/audiobookshelf`), enter the full address including the subpath. Subpath handling is covered by tests against a mock server but has not been tried against a real proxied server.
4. Plain `http://` works, for example for a server on your home network. Your password and your token then travel unencrypted, so use it only on a network you trust. Both the phone and the desktop sign-in forms show a warning under the address when it starts with `http://`.
5. Self-signed certificates are not supported: there is no option to trust one. Put a certificate your system trusts in front of the server, or use plain http on a trusted LAN.
6. If the address belongs to a server behind an Oriel gateway ([docs/remote-access.md](docs/remote-access.md)), the phone shows the code and the key fingerprint in step 2 (with Copy and Share) and waits. The server's owner approves the device once; Continue then leads to the sign-in. On the desktop, Sign In starts the request and signs in by itself after the approval.
7. In the library, a click selects a book on the desktop. Double-click it, press Return, or right-click and choose Listen to open it. On the phone a tap opens it. Downloads are in the Downloads page (sidebar on the desktop, tab on the phone); right-click a book (long press on the phone) and choose Download.
<!-- quick-start:end -->

## Remote access

If your server sits behind an Oriel gateway (an optional Cloudflare-based gateway), Sign In shows a code and the key fingerprint, the server's owner approves the device once, and no gateway password is stored on the device. Setup, the older Cloudflare Access option and the security model are in [docs/remote-access.md](docs/remote-access.md).

## Build from source

<details>
<summary>Requirements and commands for Linux, macOS and Windows</summary>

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

</details>

## Privacy and security

Oriel talks only to addresses you enter: your Audiobookshelf server, and, if you set them up, an Oriel gateway ([docs/remote-access.md](docs/remote-access.md): pairing and session requests, and then your server traffic goes through it) and a [BookBridge](docs/ebook-reader.md) ebook sync server (Settings). With the older Cloudflare Access option the Access headers go to those same hosts. There is no telemetry, no analytics and no crash reporting. There is exactly one built-in endpoint: the update check ([docs/updates.md](docs/updates.md)) asks `api.github.com` for the latest release of Oriel once per start (at most every six hours) (one request; with the off-by-default "Include release candidates" switch it asks for the 15 most recent releases instead, still one request), and only when you press Update does it download from `github.com` and GitHub's release download hosts. It sends nothing but the request itself (a plain GET with the user agent `Oriel/<version>`, no account, no token, no identifier), it can be switched off in Settings, Updates ("Check for updates on start"), and a copy installed from Google Play does not use it at all. This was checked by searching `src/` and `qml/` for URLs and for every network class in use (all pointed at one of the addresses above or at that update check; the URL literals in the UI are placeholder texts such as `https://books.example.com`). Your server, gateway or BookBridge may of course contact other services on its own; that is outside Oriel.

The access token is stored in the OS keychain (Secret Service or KWallet on Linux, Keychain on macOS, Credential Manager on Windows via QtKeychain; the Android Keystore-backed store on the phone). The password is sent to your server to sign in and is not stored. Known limit: stream and cover URLs carry the token as a `?token=` query parameter, as Audiobookshelf's own clients do, so a server or proxy that logs full URLs will log it. See [SECURITY.md](SECURITY.md).

## Documentation

- [docs/known-gaps.md](docs/known-gaps.md): what is unverified or missing
- [docs/build.md](docs/build.md), [docs/build-macos.md](docs/build-macos.md), [docs/build-windows.md](docs/build-windows.md): building and packaging
- [docs/design.md](docs/design.md), [SPEC.md](SPEC.md): design notes and spec
- [docs/api-notes.md](docs/api-notes.md): the Audiobookshelf API as Oriel uses it
- [docs/remote-access.md](docs/remote-access.md): the Oriel gateway and remote access
- [docs/updates.md](docs/updates.md): the update check and in-app update, per platform
- [docs/brand.md](docs/brand.md), [docs/naming-checks.md](docs/naming-checks.md): naming and trademark notes
- [docs/releasing.md](docs/releasing.md): versions and release steps

## Contributing

Issues and pull requests are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md), [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) and [SECURITY.md](SECURITY.md) first; changes are listed in [CHANGELOG.md](CHANGELOG.md).

## License

MIT, see [LICENSE](LICENSE). Third-party licences are in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) and `LICENSES/` (installed with the Linux, macOS and Windows packages and compiled into the Android app). Qt is used under the LGPL.
