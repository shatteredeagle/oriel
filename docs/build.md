# Building and releasing

Naming: the product is Oriel (executable `oriel`). Internal names are kept on purpose and not worth the churn: C++ namespace `abp`, the `abp_*` CMake library targets, the `ABP_*` macros and the `Abp` QML import URI. The app QML module is `OrielUi`. The app has never been released, so there is no settings or data migration from the earlier working name.

## Requirements

Qt 6.10 or newer (Core, Gui, Network, Qml, Quick, QuickControls2, Multimedia, WebSockets, TextToSpeech, Test), CMake 3.21 or newer, Ninja, a C++17 compiler. CI builds Qt 6.12.1 (Linux, macOS, Android) and 6.10.3 (Windows); nothing older is tested. The code itself needs at least Qt 6.6 (`QTextToSpeech::engineCapabilities`) and the phone shell needs 6.9 (`SafeArea`); `CMakeLists.txt` still declares 6.5 as its floor, which is not a tested version. The api lane also needs QtKeychain (`qtkeychain-qt6` on Arch, `libqt6keychain1-dev` on Debian, `brew install qtkeychain`).

## Local build and tests

    cmake --preset dev          # Debug + tests, build/dev
    cmake --build --preset dev
    ctest --preset dev          # sets QT_QPA_PLATFORM=offscreen

On a shared machine, prefix heavy builds with `nice -n 19 ionice -c3` and keep to two jobs (the presets already use `-j2`). Each packaging script has to run on its own platform (see Packaging).

Presets: `dev` (Debug, tests), `ci` (Release, tests), `release` (Release, no tests), `macos-release`. The version comes from `project(oriel VERSION ...)` in `CMakeLists.txt` (see [releasing.md](releasing.md)); dev builds append the git hash, `-DORIEL_RELEASE=ON` drops it, and `-DABP_VERSION=1.2.3` overrides the string (the packaging scripts do this from the tag).

CMake globs `qml/` (and the `src/api`, `src/audio` and `tests/*` subdirectories if they have a CMakeLists.txt). A missing lane gives a configure warning, not an error, and `main.cpp` compiles out what is missing.

## Run

    build/dev/oriel

Portable mode: put a file named `oriel.portable` next to the executable (or put "portable" in the exe name). Settings then live in `oriel-data/` next to it. The OS keychain is still used for the token.

## Packaging

All outputs land in `dist/` and are unsigned.

| Platform | Script | Output | Where to run |
|---|---|---|---|
| Linux | `packaging/linux/build-appimage.sh [version]` | `oriel-<v>-x86_64.AppImage` | a Linux machine |
| macOS | `packaging/macos/build-dmg.sh [version]` | `oriel-<v>-macos-<arch>.dmg` | a Mac, `QT_ROOT` set if Qt is not on PATH |
| Windows | `pwsh packaging/windows/build-windows.ps1 -Version <v>` | `oriel-<v>-windows-x64-setup.exe` (per-user NSIS, no admin) and `oriel-<v>-windows-x64-portable.zip` | a Windows machine |

The portable zip contains `oriel.portable`, so it keeps its data beside the exe. The installer puts the app in `%LOCALAPPDATA%\Programs\oriel` and registers an uninstaller under HKCU.

### Verification status

- Verified: Linux and macOS (Apple Silicon Mac, Homebrew Qt 6.12) configure, build and pass all ctest entries (55 at the time of writing; `ctest -N` lists them). `packaging/macos/build-dmg.sh` produced a dmg on an Apple Silicon Mac (ad-hoc signed, arm64 only); see docs/build-macos.md.
- Built in CI but never started by hand: the Windows installer and zip (docs/build-windows.md). NOT verified: a package started on a clean system, signing and notarization, an Intel or universal macOS build.
- Licensing before any release: ship the Qt LGPL texts and `THIRD-PARTY-NOTICES.md`, and do not bundle a GPL FFmpeg build of Qt (use Qt's official builds).

## Releases

The release procedure, and which pipeline produces which files, is in [releasing.md](releasing.md) (the only description of it). The packaging scripts above are what the pipelines call; run them by hand only for a local test.

Unsigned builds: macOS shows "cannot be verified" (right click, Open, or `xattr -dr com.apple.quarantine oriel.app`); Windows SmartScreen shows "unknown publisher" (More info, Run anyway).
