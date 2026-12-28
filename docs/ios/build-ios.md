# Building Oriel for iOS

Verified 2026-12-20 on an Apple M4 Mac (Xcode 27.1, iOS 27.0 and 27.1 simulator runtimes), Qt 6.12.1. Decisions and
background: `docs/ios/PLAN.md`. Only the **simulator** was built and run; a device build needs the owner's signing (section 4).

## 1. Qt for iOS

Qt 6.12 ships iOS as separate kits (simulator arm64, simulator x86_64, device) and `aqtinstall` 3.3 does not know them yet, so
`scripts/ios/fetch-qt-ios.py` downloads the archives from download.qt.io and unpacks them with the system `tar`:

    pip install aqtinstall                       # only for the host kit below
    aqt install-qt mac desktop 6.12.1 clang_64 -O ~/Qt -m qtmultimedia qtspeech qtwebsockets qtshadertools qtimageformats
    python3 scripts/ios/fetch-qt-ios.py --kit simulator_arm64      # -> ~/Qt/_ex/simulator_arm64 (the kit root; move it to ~/Qt/6.12.1-ios-sim)
    python3 scripts/ios/fetch-qt-ios.py --kit device               # later, for a real iPhone

The host kit (`~/Qt/6.12.1/macos`) must be the same version: it supplies moc, rcc, qsb and the QML tools. The iOS kit is about
7.5 GB unpacked (delete `doc/`). Nothing else is needed: no QtKeychain (the Keychain code is in `src/api/platform/ios`), no
FFmpeg (playback is AVPlayer).

## 2. Build for the simulator

    scripts/ios/build-sim.sh [build-dir]        # Xcode generator, Debug, output <build-dir>/Debug-iphonesimulator/oriel.app
    EXTRA="-DABP_DEV_TOKEN=ON" scripts/ios/build-sim.sh ~/oriel-build-ios-dev     # dev build with the smoke-test hooks
    EXTRA="-DORIEL_CARPLAY=ON" scripts/ios/build-sim.sh ~/oriel-build-ios-carplay   # compile check of the CarPlay scene

Run it on a Mac with Xcode; first build about 3 minutes, incremental about 20 s.
Defaults assume `QT_IOS_SIM=~/Qt/6.12.1-ios-sim` and `QT_HOST=~/Qt/6.12.1/macos`. Deployment target iOS 18.

Under the hood: `qt-cmake -G Xcode -DQT_HOST_PATH=... -DCMAKE_OSX_SYSROOT=iphonesimulator`, then
`cmake --build ... -- -sdk iphonesimulator`. `cmake/OrielIos.cmake` sets the plist, asset catalog, bundle id `org.oriel.client`,
automatic signing and the CarPlay switch. Tests are not cross-built (`ABP_BUILD_TESTS` is forced off for iOS).

## 3. Run in the simulator

    scripts/ios/sim-run.sh [shot-name]           # boot "iPhone 17", install, launch, screenshot to ~/ios-shots/<name>.png
    xcrun simctl openurl booted <url>; xcrun simctl io booted screenshot x.png

`scripts/ios/sim-smoke.sh` drives the dev build against a real server with a throwaway user (env: `SERVER USER_NAME PASS_FILE
BOOK SERIES EBOOK`): it logs in through the real login path (so the Keychain is used; a second launch prints
"restored a session from the credential store"), plays a book, and screenshots Home, Library, a series, Downloads, Settings and
the reader into `/tmp/oriel-shots-<name>/` together with `app.log`. The drivers behind it are `ABP_DEV_*` environment variables
in `src/app/main.cpp` (compiled only with `-DABP_DEV_TOKEN=ON`) and `MobileWindow.navigate()`.
Qt's log goes to stderr (`ABP_DEV_LOG=<file>` in dev builds); `log show` in the simulator only shows system categories.

The simulator uses the Mac's network: LAN servers (for example `http://nas.lan.example.com:13378`) are reachable.

## 4. A real iPhone (owner)

1. `fetch-qt-ios.py --kit device`, then `qt-cmake ... -DCMAKE_OSX_SYSROOT=iphoneos -DORIEL_IOS_TEAM=<TEAMID>` and build with
   `xcodebuild -sdk iphoneos -allowProvisioningUpdates`.
2. A free Apple ID in Xcode runs it for 7 days on your own phone; TestFlight and the App Store need the paid program. See
   `docs/ios/PLAN.md` sections 9 to 11 (LGPL, signing, what to request from Apple).

## 5. LGPL relinking recipe

Oriel is MIT and public; Qt is LGPL-3.0 and linked statically on iOS. To produce an app with your own Qt: build or download
your Qt 6.12 for iOS, point `QT_IOS_SIM` / the device kit at it, run the commands above. Source of the unmodified Qt used:
`https://download.qt.io/archive/qt/6.12/6.12.1/single/`. No object files are needed because the application source is public.

## 6. TestFlight (CI)

The `ios testflight` job of `.github/workflows/release.yml` builds the device app on every release tag and uploads it to TestFlight. The logic is in `scripts/ci/ios-testflight.sh` (`DRY_RUN=1` prints the commands without running them).

- **When:** tag pushes only (`v*.*.*`), after `verify tag` and the `ci` gate. The job is `continue-on-error` and `draft release` does not depend on it, so a TestFlight problem never blocks a release.
- **Skipped without secrets:** it needs `APPLE_TEAM_ID` (the 10 character team id, new) plus the existing `APPLE_API_KEY_P8_BASE64`, `APPLE_API_KEY_ID` and `APPLE_API_ISSUER_ID`. If any is missing the first step reports it and every later step is skipped, so the job is green. Pull requests and dry runs never see the secrets.
- **Signing without a manual certificate:** the project uses automatic signing (`ORIEL_IOS_TEAM`). `xcodebuild archive` and `-exportArchive` run with `-allowProvisioningUpdates -authenticationKeyPath/-authenticationKeyID/-authenticationKeyIssuerID`, so Apple creates and holds the certificate and provisioning profile (cloud-managed); nothing is imported into a keychain. The key's role must allow that and uploads: Admin or App Manager.
- **Upload:** the archive is exported with `method` `app-store-connect` and `destination` `export` (an `.ipa`), then sent with `xcrun altool --upload-app --apiKey --apiIssuer`. This was chosen over `destination` `upload` because it keeps the `.ipa` as a separate, inspectable step and altool reports upload errors on their own. altool reads the key as `AuthKey_<id>.p8` from `~/.private_keys`; the script writes it there (and to a temp directory for xcodebuild) with mode 0600 from the secret, never prints it, and deletes both in an `always()` step.
- **Build number:** `CFBundleShortVersionString` is `X.Y.Z`. `CFBundleVersion` is `<major*10000+minor*100+patch>.<github.run_number>`, for example `301.57` (`-DORIEL_IOS_BUILD_NUMBER`, `cmake/OrielIos.cmake`), so every upload is unique and rises with the version. Without that option (the simulator build) it stays `X.Y.Z`.
- **Qt:** the device kit (`fetch-qt-ios.py --kit device`, root `$HOME/Qt-ios/_ex/device`) is cached like the simulator kit; the macOS kit supplies host tools.

Owner steps before the first run: create the app record for `org.oriel.client` in App Store Connect (if the name is taken, "Oriel Audiobooks"), add the `APPLE_TEAM_ID` secret, and make sure the API key has the Admin or App Manager role. The job has never run against Apple's servers; the first tag with the secrets is the test.

Distribution licence note: shipping an MIT app that statically links LGPL Qt through TestFlight is the contested route described in `docs/ios/PLAN.md` section 9 and `docs/licensing.md`. The owner chose it knowingly. Those sections are unchanged.
