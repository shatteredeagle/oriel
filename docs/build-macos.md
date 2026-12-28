# Building and shipping on macOS

Verified on an Apple Silicon Mac (Apple M4, macOS 27.0, Xcode 27.1, Homebrew Qt 6.12.1) on 2026-12-17. See "What is verified" at the end.

## Prerequisites (Homebrew)

    brew install qt cmake ninja qtkeychain ffmpeg    # ffmpeg only for tests/audio fixtures (ffmpeg, ffprobe on PATH)

`qtkeychain` is required: `src/api` links `Qt6Keychain`, the build stops without it. Configure with `-DCMAKE_PREFIX_PATH=/opt/homebrew`.

Qt from the online installer works too: set `QT_ROOT=~/Qt/6.x/macos` (and put qtkeychain's prefix on `CMAKE_PREFIX_PATH`).

## Build and test

    cmake -S . -B ~/abp-build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=/opt/homebrew
    cmake --build ~/abp-build -j4
    cd ~/abp-build && ctest --output-on-failure

If the repo is synced to the Mac between runs, the sync can delete `build/` inside it, so build outside the repo (`~/abp-build`) or do configure, build and test in one job.

Tests on macOS run on the `cocoa` platform, not `offscreen` (`tests/audio/CMakeLists.txt` sets this on Apple). Qt's AVFoundation backend never loads media under `offscreen`, so `tst_qtoutput` fails there (position stays 0). `cocoa` needs the WindowServer (a logged-in session; an ssh job on the Mac is enough), and no window appears.

## Package a dmg

    pip install dmgbuild==1.6.7                                  # lays out the installer window (no Finder needed); a venv is fine
    eval "$(scripts/ci/install-qt-macos.sh)"                    # official Qt 6.12.1 + QtKeychain into ~/Qt-ci (what releases use)
    QTKEYCHAIN_ROOT="${CMAKE_PREFIX_PATH#*:}" packaging/macos/build-dmg.sh 0.2.0
    # Homebrew Qt for a quick local dmg: QT_ROOT=/opt/homebrew STRICT_MINOS=0 packaging/macos/build-dmg.sh 0.2.0 (raises the declared minimum macOS to what the bottles need)

Output: `dist/oriel-<version>-macos-<arch>.dmg` (about 57 MB, arm64). The script builds `macos-release` (deployment target 14.4, see the note on the real minimum under "What the bundle contains"), makes `oriel.icns` from `packaging/icons/oriel-1024.png` (placeholder icon), runs `macdeployqt -qmldir=qml`, deletes plugins whose frameworks Homebrew's split Qt does not provide (QtPdf image plugin, Qt Virtual Keyboard, Qt3D/Timeline quick plugins; leaving them makes macOS load a second copy of QtCore from `/opt/homebrew`), then ad-hoc signs (`codesign -s -`, needed for arm64 to run at all).

The installer window comes from `packaging/macos/dmg/`: `settings.py` (dmgbuild settings: 660x400 window, icon size 128, `Oriel.app` at (180,170), the Applications link at (480,170), `LICENSE` and `THIRD-PARTY-NOTICES.md` at y=560 below the window), `make-dmg.sh` (joins `background.png` and `background@2x.png` into a multi-resolution TIFF with `tiffutil -cathidpicheck`, then runs dmgbuild) and `test-dmg.sh` (packs a stub app and checks the layout; the CI macOS job runs it). Finder draws the icon labels itself, black in light mode and white in dark mode, so the background has a flat mid-blue band behind them that gives at least 4.5:1 against both. `python3 mockups/dmg/make.py` re-renders the backgrounds and mock PNGs and fails if that contrast drops; keep its icon coordinates equal to `settings.py`.

The dmg is not notarized unless the release workflow does it. Gatekeeper says "cannot be verified": right click, Open, or `xattr -dr com.apple.quarantine Oriel.app`.

## What the bundle contains

- `Info.plist` comes from `packaging/macos/Info.plist.in`. Bundle id `org.oriel.client` is the chosen id (decided 2026-12-17); if a domain is ever registered, change it (`MACOSX_BUNDLE_GUI_IDENTIFIER` in `CMakeLists.txt`, plus `kAppUserModelId` in `src/audio/platform/win/smtc.cpp` and the Linux application id) once a domain or GitHub handle is chosen. Category `public.app-category.music`, high-DPI on. `LSMinimumSystemVersion` and the deployment target say macOS 14.4, and that is what the bundle needs: Qt's official macOS binaries (the release build) have `minos` 14.4, QtKeychain is built with the same target, and `build-dmg.sh` fails if any bundled Mach-O file needs more (a Homebrew-Qt dmg measured 26 to 27 and needs `STRICT_MINOS=0`, which raises the declared minimum). Check `vtool -show-build` on the bundled libraries before changing the number.
- No microphone, camera or network usage strings: the app records nothing. Only `NSLocalNetworkUsageDescription` is set (macOS asks before an app talks to LAN hosts such as `http://192.0.2.10:13378`). Qt networking bypasses App Transport Security, so plain http servers need no exception.
- Style: `main.cpp` selects `macOS` (Qt Quick Controls native style, not Fusion) on macOS. Qt prints "The current style does not support customization" for any Control with a custom `contentItem`/`background`, which proves the native style is active. Such controls (for example the library switcher Button in `Sidebar.qml`) fall back to default rendering; the UI lane should use a non-customized control or `import QtQuick.Controls.Basic` for them.
- Media keys / Control Center / lock screen: `src/audio/platform/mac/mediasession_mac.mm` (MPNowPlayingInfoCenter + MPRemoteCommandCenter: play, pause, toggle, stop, next/previous chapter, skip +-30 s, change playback position, title = chapter, artist, album, duration, elapsed, rate, artwork loaded from the cover URL). The playback-rate command is left disabled, rate is set in the app.

## Signing, hardened runtime, notarization

The GitHub release workflow does all of this on a tag push when the six `MACOS_*` / `APPLE_API_*` secrets are set ([releasing.md](releasing.md#macos-signing-and-notarization-secrets-github)); without them it ships an ad-hoc `-unsigned.dmg`. The steps below are the same thing by hand.

A stable Developer ID signature also fixes the repeated keychain prompts after an update: the keychain ties an item's access to the app's code signature, and an ad-hoc signature changes with every build, so macOS asks again for the stored sign-in token. With the same Developer ID identity every release, the access carries over (it may ask once when moving from an ad-hoc build to the first signed one).

Prerequisites: Apple Developer Program membership, a "Developer ID Application" certificate in the login keychain, an app-specific password or an App Store Connect API key for `notarytool`.

1. Final bundle id in `CMakeLists.txt`.
2. Sign with hardened runtime and the entitlements in `packaging/macos/entitlements.plist` (JIT and unsigned executable memory, which Qt's QML JavaScript engine needs under the hardened runtime):

        MACOS_SIGN_IDENTITY="Developer ID Application: Your Name (TEAMID)" packaging/macos/build-dmg.sh 0.2.0

   The script then runs `macdeployqt -codesign=...` and re-signs the bundle with `--options runtime --timestamp --entitlements`. Check with `codesign --verify --deep --strict -v oriel.app` and `spctl -a -vv oriel.app` (will say "Unnotarized Developer ID" until step 3).
3. Notarize and staple the dmg:

        xcrun notarytool store-credentials abp-notary --apple-id you@example.com --team-id TEAMID    # once
        xcrun notarytool submit dist/oriel-0.2.0-macos-arm64.dmg --keychain-profile abp-notary --wait
        xcrun stapler staple dist/oriel-0.2.0-macos-arm64.dmg
        spctl -a -t open --context context:primary-signature -vv dist/oriel-0.2.0-macos-arm64.dmg

   If notarization rejects the bundle, `xcrun notarytool log <id> --keychain-profile abp-notary` lists the offending binary (usually an unsigned nested dylib; sign it with the same identity and `--options runtime`).
4. Sign the dmg itself too if wanted: `codesign --sign "$ID" --timestamp dist/*.dmg` before submitting.
5. A universal binary needs a universal Qt; Homebrew Qt is arm64 only, so the dmg is arm64 (Apple silicon). Intel Macs would need a second build on an Intel host.

## What is verified (Apple Silicon Mac, 2026-12-17)

- Configure, build (Debug, dev tests) and `macos-release` build with AppleClang 21, 0 errors; `mediasession_mac.mm` compiles with no warnings.
- ctest: api_models, api_session, api_live (skipped without env), tst_player, tst_qtoutput (real AVFoundation playback of generated AAC, gapless and cross-file seek), tst_macmediasession (real MPNowPlayingInfoCenter and MPRemoteCommandCenter: metadata, rate, elapsed, paused/stopped state, next/previous enablement), downloads tests pass. `api_client` failed on the Mac in later runs on `TstClient::libraries()` (mock server wait) while another lane was editing `tests/api`; it passed in the first run.
- `build-dmg.sh` end to end: bundle (no `/opt/homebrew` references, no duplicate-Qt warnings), `oriel.icns`, ad-hoc signature, dmg.
- The bundled app starts and stays running (login screen, no server configured).

Not verified: media keys and Control Center with a real playing book (the tests call the OS APIs but cannot press a key), screenshots of the macOS-styled UI (screencapture fails from ssh and launchd jobs with "could not create image from display"), signing, notarization, Intel build, a run against a real server from the Mac.
