# Building Oriel for iOS

Verified 2026-12-20 on an Apple M4 Mac mini (Xcode 27.1, iOS 27.0 and 27.1 simulator runtimes), Qt 6.12.1. Decisions and
background: `docs/ios/PLAN.md`. Only the **simulator** was built and run; a device build needs the owner's signing (section 4).

## 1. Qt for iOS

Qt 6.12 ships iOS as separate kits (simulator arm64, simulator x86_64, device) and `aqtinstall` 3.3 does not know them yet, so
`scripts/ios/fetch-qt-ios.py` downloads the archives from download.qt.io and unpacks them with the system `tar`:

    pip install aqtinstall                       # only for the host kit below
    aqt install-qt mac desktop 6.12.1 clang_64 -O ~/Qt -m qtmultimedia qtspeech qtwebsockets qtshadertools qtimageformats
    python3 scripts/ios/fetch-qt-ios.py --kit simulator_arm64      # -> ~/Qt/_ex/simulator_arm64 (move it to ~/Qt/6.12.1-ios-sim)
    python3 scripts/ios/fetch-qt-ios.py --kit device               # later, for a real iPhone

The host kit (`~/Qt/6.12.1/macos`) must be the same version: it supplies moc, rcc, qsb and the QML tools. The iOS kit is about
7.5 GB unpacked (delete `doc/`). Nothing else is needed: no QtKeychain (the Keychain code is in `src/api/platform/ios`), no
FFmpeg (playback is AVPlayer).

## 2. Build for the simulator

    scripts/ios/build-sim.sh [build-dir]        # Xcode generator, Debug, output <build-dir>/Debug-iphonesimulator/oriel.app
    EXTRA="-DABP_DEV_TOKEN=ON" scripts/ios/build-sim.sh ~/oriel-build-ios-dev     # dev build with the smoke-test hooks
    EXTRA="-DORIEL_CARPLAY=ON" scripts/ios/build-sim.sh ~/oriel-build-ios-carplay   # compile check of the CarPlay scene

Run it through `labrun macmini` from the herdr box (the Mac mini has Xcode); first build about 3 minutes, incremental about 20 s.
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

The simulator uses the Mac's network: LAN servers (for example `http://tower.lan.example.com:13378`) are reachable.

## 4. A real iPhone (owner)

1. `fetch-qt-ios.py --kit device`, then `qt-cmake ... -DCMAKE_OSX_SYSROOT=iphoneos -DORIEL_IOS_TEAM=<TEAMID>` and build with
   `xcodebuild -sdk iphoneos -allowProvisioningUpdates`.
2. A free Apple ID in Xcode runs it for 7 days on your own phone; TestFlight and the App Store need the paid program. See
   `docs/ios/PLAN.md` sections 9 to 11 (LGPL, signing, what to request from Apple).

## 5. LGPL relinking recipe

Oriel is MIT and public; Qt is LGPL-3.0 and linked statically on iOS. To produce an app with your own Qt: build or download
your Qt 6.12 for iOS, point `QT_IOS_SIM` / the device kit at it, run the commands above. Source of the unmodified Qt used:
`https://download.qt.io/archive/qt/6.12/6.12.1/single/`. No object files are needed because the application source is public.
