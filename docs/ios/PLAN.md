# Oriel for iOS: plan and decisions

Written 2026-12-20, updated as the build taught us things (section 13 is the running log). This supersedes the
"recommendation" parts of `docs/mobile/ios-design.md` where they differ; that document stays as background. Everything
below was decided for the Qt 6.12.1 / Xcode 27.1 / iOS 27 simulator toolchain on the build Mac.

## 0. Summary of decisions

| Topic | Decision |
|---|---|
| Process model | One process. The core (`OrielCore`, via `AppContext`) runs in-process, exactly like the desktop path, with the phone shell `qml/mobile/MobileWindow.qml`. No `--remote`/`--core`, no `:core` process, no IPC |
| Audio engine | New `AvPlayerAudioOutput` (Objective-C++, AVFoundation `AVPlayer`) behind the existing `IAudioOutput`. Qt Multimedia's media backend is not used: the Qt Multimedia library is linked only because Qt TextToSpeech depends on it, with its FFmpeg plugin excluded (`qt_import_plugins(... EXCLUDE_BY_TYPE multimedia)`) |
| Why not Qt Multimedia | Qt's iOS binaries contain only the FFmpeg media plugin (`plugins/multimedia/ffmpeg`; there is no `darwin` AVFoundation plugin in the iOS kit, verified on the installed 6.12.1 kit). That means bundling FFmpeg (size, one more licence surface, no hardware-backed background/route integration), and Qt then owns the audio session. AVPlayer gives system-managed buffering, native HLS, pitch-corrected rate, Now Playing integration and background behaviour with no extra libraries |
| Auth headers and ATS for streaming | https URLs: `AVURLAssetHTTPHeaderFieldsKey` option on `AVURLAsset`, filled from `RequestGate::headersFor(url)` (gateway `X-Oriel-Session`, Cloudflare Access id/secret). **http URLs: always through the existing loopback `StreamProxy`** (127.0.0.1), because AVPlayer on iOS 27 rejects cleartext with error -1022 even with `NSAllowsArbitraryLoadsForMedia` and even `NSAllowsArbitraryLoads` (measured, section 4). The relay adds the headers itself |
| Audio session | `AVAudioSessionCategoryPlayback`, mode `SpokenAudio`; interruption and route-change handling; media-services-reset rebuild |
| Lock screen | `IosMediaSession` = the mac `MPNowPlayingInfoCenter`/`MPRemoteCommandCenter` code (`mediasession_mac.mm`) compiled for iOS with `UIImage` artwork, 15/30 s skip intervals from preferences, rate command enabled |
| Token store | Own `AppleTokenStore` on the Keychain Services C API (`kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly`). QtKeychain is not used on iOS (see 5) |
| Device key (gateway) | `SecureEnclaveKeyStore : IKeyStore`, P-256 key generated inside the Secure Enclave; signatures come back as DER and are converted to raw r\|\|s in C++ (`SigFormat`) |
| Downloads | v1: the existing `DownloadManager` (foreground + while audio plays, wrapped in a background task); background `URLSession` is a later seam |
| Reachability | `NWPathMonitor` (metered = expensive or constrained path) behind `INetworkMonitor`; online/offline signals come from Qt's `QNetworkInformation` `applenetworkinformation` backend, which exists on iOS (verified in the log) |
| CarPlay | Not enabled. Scene delegate + templates are in the tree behind `-DORIEL_CARPLAY=ON` (compile-checked), plus an entitlements file; owner requests the entitlement from Apple (section 9) |
| Licensing | Qt is LGPL-3.0 and static on iOS: obligations and App Store position in section 10. Repo is public and MIT, relink material is published in-tree |
| Reader / TTS | EPUB reader is Qt Quick, works unchanged. TTS through Qt TextToSpeech's iOS plugin (AVSpeechSynthesizer) |
| Signing | Simulator needs none. Device/TestFlight: automatic signing with the team; owner checklist in section 11 |
| Tests | ctest on the build Mac covers the core and the new Objective-C++ units; QML tests offscreen; simulator smoke through `xcrun simctl` (section 12) |

## 1. Source map (what exists, what iOS needs)

Checked against the tree at commit `c2f54ee`.

| Seam | File | Android | iOS |
|---|---|---|---|
| Audio output | `src/audio/audiooutput.h` (`IAudioOutput`) | `Media3AudioOutput` over JNI | `src/audio/platform/ios/avplayeroutput.{h,mm}` |
| OS media session | `src/audio/platform/mediasession.h`, `mediasession_factory.cpp` | `android::createAndroidMediaSession` | `src/audio/platform/ios/mediasession_ios.{h,mm}` (shares mac code) |
| Audio session | none (desktop) | Media3 owns it | `src/audio/platform/ios/audiosession_ios.{h,mm}` |
| Token store | `src/api/token_store.h` (`ITokenStore`) | `AndroidTokenStore` (Keystore) | `src/api/platform/ios/token_store_ios.{h,mm}` |
| Device key | `src/api/device_identity.h` (`IKeyStore`) | `AndroidKeystoreKeyStore` | `src/api/platform/ios/device_key_ios.{h,mm}` |
| Metered/online | `src/app/network_monitor.h`, `reachability.h` | `ConnectivityManager` over JNI | `src/app/ios/network_monitor_ios.mm` (`NWPathMonitor`) |
| Platform services | `src/app/platform_services.h` | JNI | `src/app/ios/platform_services_ios.mm` (idle timer, settings URL, backup exclusion) |
| Core hosting | `src/app/oriel_core.h` | headless `:core` process | in-process (`AppContext`), as desktop |
| UI entry | `qml/Main.qml` | `MobileWindow` (os == android) | `MobileWindow` (os == ios; already in `Main.qml`) |
| Packaging | `CMakeLists.txt`, `packaging/android` | Gradle | `packaging/ios/{Info.plist.in,LaunchScreen.storyboard,Assets.xcassets,entitlements}` |

The Android design's IPC protocol (`docs/mobile/ipc-protocol.md`) is not used on iOS. Everything it solved (a service
process that survives the UI, Binder-style IPC) has no iOS counterpart: the OS keeps one process alive while it plays audio.

## 2. Process model (a)

- `main()` takes the desktop in-process path (`AppContext`, `PlatformServices`, `QQmlApplicationEngine`). `--remote` and
  `--core` are never started on iOS; `Q_OS_ANDROID` branches stay untouched.
- `QQuickStyle::setStyle("Basic")` is already applied for `Q_OS_IOS` in `main.cpp`.
- `qml/Main.qml` already treats `Qt.platform.os === "ios"` as mobile.
- Because the core lives in the UI process, the app must flush sync state when the app goes to the background
  (`applicationStateChanged`): `OrielCore` already has `setUiVisible`; the iOS layer additionally opens a
  `UIApplication beginBackgroundTask` around the final sync (done in `platform_services_ios.mm`, section 3.3).

## 3. Audio

### 3.1 Engine: `AvPlayerAudioOutput`

Same behavioural contract as `QtAudioOutput` (two slots ping-pong so a multi-file book swaps gaplessly):

- Slot = `AVPlayer` + current `AVPlayerItem`, url, `loaded`, `wantPlay`, `pendingStart`.
- `setSource(url, startMs)`: if the standby slot already holds the url and is ready, swap; else build `AVURLAsset` with the
  header options, `replaceCurrentItemWithPlayerItem`, remember `pendingStart`.
- `preload(url)`: build the item in the standby slot (`preferredForwardBufferDuration` default; `automaticallyWaitsToMinimizeStalling`).
- Position: `addPeriodicTimeObserver` every 250 ms on the main queue, emitted as `positionChanged`.
- State: KVO on `AVPlayerItem.status` (ready: apply pending seek with zero tolerance, then play if wanted; failed:
  `errorOccurred`), KVO on `AVPlayer.timeControlStatus` (`waitingToPlayAtSpecifiedRate` maps to `bufferingChanged(true)`),
  `AVPlayerItemDidPlayToEndTimeNotification` -> `finished()`.
- Rate: `player.defaultRate = rate`, `player.rate = rate` while playing, `item.audioTimePitchAlgorithm = Spectral`
  (pitch preserved; `TimeDomain` is the cheaper alternative for speech and is a one-line change).
- Volume: `player.volume` (the caller already shapes the gain, including the sleep-timer fade); mute: `player.muted`.
- Seeks use `seekToTime:toleranceBefore:toleranceAfter:` with zero tolerance (audiobook positions must be exact).
- Everything is posted to the Qt thread; KVO blocks run on the main queue which is the Qt main thread on iOS.
- Formats: AVFoundation plays mp3, AAC/m4a/m4b, ALAC, FLAC, WAV, and HLS. It does not play Ogg Vorbis or most Opus: those
  surface as `errorOccurred` with a clear message; the planned fix is the server's HLS transcode (`docs/mobile/ios-design.md` 3.5).

### 3.2 Why not Qt Multimedia's FFmpeg backend

Qt's iOS kit ships only the FFmpeg plugin. Using it means `qt_add_ios_ffmpeg_libraries` (about 30 MB of FFmpeg static libs
in the app), another licence surface (LGPL FFmpeg statically linked on a platform that is already the hard case), software
decode on the CPU, a Qt-managed audio session that the app must race against, and no HLS. AVPlayer is the platform
player: it is what the lock screen, AirPlay and CarPlay expect, and it needs no third-party code.

### 3.3 Session, interruptions, background

- `AudioSessionIos` (one `.mm`): `setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio
  routeSharingPolicy:LongFormAudio` (`LongFormAudio` so AirPlay 2 and Bluetooth treat it as long-form), activated when
  playback starts; observers for `AVAudioSessionInterruptionNotification` (began: report as buffering/paused without
  accruing listened time; ended with `ShouldResume`: resume; otherwise pause), `AVAudioSessionRouteChangeNotification`
  (old device unavailable -> pause, respecting `PlayerController::pauseOnUnplug`), `AVAudioSessionMediaServicesWereResetNotification`
  (rebuild players, restore position).
- `Info.plist`: `UIBackgroundModes = [audio]`. No silent-audio tricks.
- Background task: `platform_services_ios.mm` wraps the stop/pause sync in `beginBackgroundTaskWithExpirationHandler`.

### 3.4 Now Playing and remote commands (`IosMediaSession`)

`mediasession_mac.mm` is shared: `#if TARGET_OS_IOS` swaps `NSImage` for `UIImage` and the AppKit import for UIKit, enables
`changePlaybackRateCommand` (supported rates from preferences), and sets `skipForward/BackwardCommand.preferredIntervals`
from `Prefs.skipForward`/`skipBack` (defaults 30 and 15) so the lock screen shows 15/30 s buttons. Artwork comes from
`CoverCache`/the cover URL as on macOS. Next/previous track commands follow `setCapabilities` as on macOS.
`MPNowPlayingInfoCenter` title = chapter, album = book, elapsed/duration, rate; the artwork `MPMediaItemArtwork` handler
returns a `UIImage` scaled to the requested size.

### 3.5 Sleep timer and speed

Both live in `PlayerController` (platform independent; the fade writes `setVolume`). Nothing iOS-specific beyond the rate
property above. Sleep timer works while backgrounded because audio keeps the process running; it must not rely on timers
after a pause (documented limitation, same as design doc 3.3).

### 3.6 Header injection (b)

AVPlayer cannot take a header per request through the public API; the long-standing `AVURLAssetHTTPHeaderFieldsKey` option
(string key, still honoured through iOS 27 for progressive and HLS playlist/segment requests on the same host) does. The
`AvPlayerAudioOutput` asks `headersFor(url)` (a `std::function<QMap<...>(QUrl)>` set by `OrielCore`, same hook name as
`Media3AudioOutput::setHeaderProvider`) when creating an item and refreshes on `RequestGate::gatewayChanged` by rebuilding
the active item at the current position (the gateway session rolls roughly every 30 minutes, like Android). If the key stops
working, `ABP_IOS_STREAM_PROXY=1` routes through the existing loopback `StreamProxy` (cleartext to 127.0.0.1 is allowed by
`NSAllowsLocalNetworking`).

## 4. Network and ATS (d)

- `NWPathMonitor` on a private queue; `metered = path.isExpensive || path.isConstrained`; online = status satisfied. It
  backs both `INetworkMonitor` (Wi-Fi only download policy) and the `ReachabilityWatcher` regained/lost signals (a
  transport change while online also emits `regained`, as on other platforms).
- `NSLocalNetworkUsageDescription` set. No `NSBonjourServices` (no Bonjour discovery).
- ATS (measured on the iOS 27 simulator, 2026-12-20): Qt networking (`QNetworkAccessManager`) is not subject to ATS, but AVPlayer is.
  Audiobookshelf servers are very often plain `http://` on a LAN. `http://nas.lan.example.com:13378` failed with
  `NSURLErrorAppTransportSecurityRequiresSecureConnection` (-1022) with `NSAllowsArbitraryLoadsForMedia` set, and still with
  `NSAllowsArbitraryLoads` set. Decision: cleartext streams never reach AVFoundation. `AvPlayerAudioOutput::setUrlRewriter` sends
  every http URL (and any URL needing the Cloudflare token) through `StreamProxy` on 127.0.0.1, and `Info.plist` carries
  `NSAllowsLocalNetworking` (covers exactly that loopback hop) plus `NSAllowsArbitraryLoadsForMedia` (harmless, kept for older
  systems). App Review justification: no cleartext request to a remote host is made by AVFoundation; the relay is in-process.

## 5. Storage (c) and secrets

- Token: `AppleTokenStore` (`SecItemAdd/CopyMatching/Delete`, service `oriel`, `kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly`).
  Rationale for not using QtKeychain: its iOS accessibility class is not configurable and writes fail while the device is
  locked, but sync runs with the phone locked (audio playing); also avoids a static cross-build of a third-party library.
  Implemented as the iOS case of `KeychainTokenStore` via a new `ABP_APPLE_KEYCHAIN` branch. `QtKeychain` is still required
  on desktop/mac and untouched.
- Keychain items survive app deletion: a token without the matching server in `QSettings` is treated as stale and deleted at
  first launch (already the behaviour of `Session::restore`, verified in tests).
- Data: `QStandardPaths::AppDataLocation` in the sandbox; downloads are marked `NSURLIsExcludedFromBackupKey`.
- Downloads: the unchanged `DownloadManager`, run in the foreground and while audio plays. `beginBackgroundTask` covers a
  short app switch. Later seam: `IBackgroundTransfer` over a background `URLSessionConfiguration`.

## 6. Device key for the gateway (f)

`SecureEnclaveKeyStore` creates `kSecAttrTokenIDSecureEnclave`, `kSecAttrKeyTypeECSECPrimeRandom` 256-bit key with access
control `kSecAccessControlPrivateKeyUsage` and `kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly` (no biometry prompt: the
gateway polls in the background), tag `org.oriel.client.gateway-key`. `SecKeyCreateSignature(kSecKeyAlgorithmECDSASignatureMessageX962SHA256)`
returns DER; `SigFormat::derToRaw` (C++, unit tested without a device) converts it to the 64-byte r||s the gateway checks
(it pads or trims each integer to 32 bytes). The public key is exported with `SecKeyCopyExternalRepresentation`
(`04 || X || Y`, drop the first byte). The simulator has no Secure Enclave: `generate` falls back to a Keychain-held
software P-256 key through `SoftwareKeyStore` (`kind()` reports `"software"`), chosen with `TARGET_OS_SIMULATOR`.

## 7. CarPlay (e)

Not enabled in v1. In the tree behind `-DORIEL_CARPLAY=ON`:

- `src/app/ios/carplay/CarPlaySceneDelegate.mm`: `CPTemplateApplicationSceneDelegate`; root `CPTabBarTemplate` of
  `CPListTemplate`s (Continue, Library, Downloads) fed by a snapshot of the catalog (`browse_snapshot.h`), and
  `CPNowPlayingTemplate` with skip buttons. Plays through the same `PlayerController`.
- `packaging/ios/CarPlay.entitlements`: `com.apple.developer.carplay-audio = true`.
- `packaging/ios/Info-CarPlay.plist.fragment`: `UIApplicationSceneManifest` with the CarPlay scene
  (`CPTemplateApplicationSceneSessionRoleApplication`). A scene manifest also changes how the main window is created
  (UIScene lifecycle): the phone scene must be declared as well, and Qt 6.12's iOS plugin has to adopt it. That coexistence
  is the open risk, which is why this stays off until the entitlement exists and a device is available. Without the
  entitlement the app still shows Now Playing in the car and responds to its buttons through `MPRemoteCommandCenter`.

How the owner requests the entitlement is in section 11.

## 8. Reader and TTS (h)

The EPUB reader is Qt Quick plus the reader module (no WebView): unchanged. TTS: Qt TextToSpeech's `darwin` plugin
(AVSpeechSynthesizer); installed with the `qtspeech` module, linked when `ABP_TTS=AUTO` finds it. Speech continues in the
background only while the audio session is active (UIBackgroundModes audio); not promised in v1.

## 9. Qt, LGPL and the stores (g)

Facts: Oriel is MIT. Qt is used under LGPL-3.0-only (Qt Core, Gui, Network, Qml, Quick, QuickControls2, WebSockets, plus
TextToSpeech; no GPL-only modules, checked in `docs/licensing.md`). On iOS Qt can only be linked statically (iOS forbids
loading unsigned/third-party dylibs from the sandbox in practice and Qt's iOS kit is static).

Obligations (LGPL-3.0 section 4) and how they are met:

| Obligation | How |
|---|---|
| Notices and licence texts | `THIRD-PARTY-NOTICES.md`, `LICENSES/*` bundled in the `.app` (`Resources/licenses`, as on macOS) and shown in Settings > About |
| Source of Qt as used | the exact version (6.12.1, unmodified official binaries) with links to download.qt.io sources and a written offer in the notices |
| Let the user relink with a modified Qt | the application is open source: the complete corresponding source of Oriel is the public repository, and `docs/ios/build-ios.md` + `scripts/ios/*` reproduce the exact build from source against any Qt 6.12.x of the user's choosing, producing a runnable `.app` (re-signed with the user's own Apple ID, free accounts allowed). Object files are therefore not needed: the application's complete source is available, which is the stronger form of the relinking requirement for an open application |
| No technical restriction | Apple's DRM (FairPlay encryption of App Store binaries) is the contested part, see below |

Store position, honestly: the LGPL requires that recipients can modify the library and run the result; the App Store
distributes only Apple-signed, FairPlay-encrypted binaries, and a user cannot install their own build over the store copy.
Qt's own FAQ says online stores "may have rules that are in conflict with the LGPL". There is no authoritative statement
either way for an MIT app plus LGPL Qt, so:

1. Building and running on your own devices (free Apple ID, 7-day provisioning, or paid): no question at all.
2. Distributing the source, plus an unsigned `.ipa` for sideloading (AltStore/SideStore) alongside GitHub releases: LGPL is
   satisfied (users can rebuild and re-sign). Allowed by Apple's terms for the user's own signing.
3. TestFlight/App Store: legally contested. Two defensible routes: (a) a Qt commercial licence (cost, removes the question),
   (b) rely on the "source available and rebuildable" argument plus the explicit statement in the app and store listing that
   Qt is LGPL and users can rebuild (several LGPL-Qt apps are on the store, but this is not a safe harbour). The project
   owner decides; the recommendation is (2) for now and asking The Qt Company in writing before (3). `docs/licensing.md`
   section "iOS and the App Store" stays the authoritative caveat.

TestFlight implications: needs the paid Apple Developer Program, an App Store Connect app record, export-compliance answers
(the app uses only exempt/standard HTTPS: `ITSAppUsesNonExemptEncryption = NO` is set in Info.plist), a privacy policy URL and
privacy "nutrition label" (no data collected by the developer). External testers need beta app review.

## 10. Signing and provisioning (i)

Simulator builds are unsigned (ad hoc `-`). For a device: `CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM=<team>` with
`CODE_SIGN_STYLE=Automatic`, `PRODUCT_BUNDLE_IDENTIFIER=org.oriel.client`. The team that exists on the build Mac is a
Developer ID team (macOS distribution outside the Mac App Store); that identity does not sign iOS apps. What iOS needs:

- A free Apple ID in Xcode (Settings > Accounts) is enough to run on the owner's own iPhone (7-day certificates, no
  TestFlight, limited capabilities: no CarPlay, no App Groups).
- The paid Apple Developer Program (99 USD/year) for: TestFlight, App Store, a stable bundle id, CarPlay entitlement request.
  If the Developer ID team is a paid Program membership, it already covers iOS: the owner only has to register the App ID
  `org.oriel.client` (Certificates, Identifiers & Profiles) or let Xcode do it with automatic signing.

## 11. What the owner must do

1. Decide the distribution route (section 9) and, if store distribution, write to The Qt Company about LGPL on the App Store
   or buy a licence.
2. Confirm the Apple Developer Program membership is paid and that the team is allowed to create iOS App IDs; sign the
   latest agreements in App Store Connect.
3. Plug in an iPhone, enable Developer Mode (Settings > Privacy & Security), trust the Mac; in Xcode add the Apple ID.
   Then build with the `device` kit (`docs/ios/build-ios.md`), automatic signing.
4. TestFlight: create the app record (bundle id `org.oriel.client`, name "Oriel" may be taken: have a fallback such as
   "Oriel Audiobooks"), upload with `xcodebuild -exportArchive`/Transporter (not done by this work), add testers, privacy
   policy URL.
5. CarPlay: request the "CarPlay Audio App" entitlement at https://developer.apple.com/contact/carplay/ (Account Holder
   only): app name, category Audio, description of the CarPlay experience, what templates are used (List, Tab Bar,
   Now Playing), a contact. Apple answers by email and, when granted, adds the capability for the App ID; then enable
   `-DORIEL_CARPLAY=ON`, add the entitlement to the provisioning profile (Xcode: Signing & Capabilities) and test with the
   CarPlay simulator (`I/O > External Displays > CarPlay`) and a real head unit.
6. Provide an app icon review: the placeholder icon (`packaging/icons/oriel-1024.png`) is what the catalog is generated from.

## 12. Test strategy (j)

- Core logic: ctest on the build Mac (macOS build, existing suites). New pure-C++ units (`SigFormat` DER conversion, header
  provider) run in the same ctest.
- New Objective-C++ units compile for macOS too where AVFoundation/Security are the same (token store, key store software
  fallback): `tests/audio/tst_avplayer_output.mm` is a macOS-hosted test of `AvPlayerAudioOutput` against a generated
  fixture (like `tst_qtoutput`). The iOS-only parts (`AVAudioSession`, `UIApplication`) are compile-checked in the simulator
  build and exercised by the simulator smoke run.
- QML: existing offscreen QML tests keep running on Linux.
- Simulator smoke (`scripts/ios/sim-smoke.sh`): `xcrun simctl boot`, `install`, `launch`, `openurl`, `io booted
  screenshot`, `spawn log`; screenshots are checked by eye. No XCTest, no XCUITest. Login against the real server with a
  throwaway ABS user.
- Real device behaviours not coverable in the simulator (lock-screen buttons, call interruption, Secure Enclave, background
  suspension, CarPlay) are listed in the final report as unverified.

## 13. Running log

- Qt 6.12.1 for iOS is split into `simulator_arm64`, `simulator_x86_64` and `device` repositories; aqtinstall 3.3 cannot install them.
  `scripts/ios/fetch-qt-ios.py` does (see `docs/ios/build-ios.md`). Installed under `~/Qt/6.12.1-ios-sim` and `~/Qt/6.12.1/macos`
  on the build Mac (Homebrew's Qt is macOS only).
- The iOS kit has no AVFoundation ("darwin") media plugin, only FFmpeg: confirmed, drives decision 3.2.
- Qt TextToSpeech links Qt Multimedia as a library; excluded its FFmpeg plugin instead of dropping TTS.
- `QProcess` does not exist on iOS: `--remote`/`--core` code is `#ifndef Q_OS_IOS` in `main.cpp`.
- `slots`/`emit` are Qt macros: no C++ member may be called `slots` in a header that includes Qt.
- Window needs `Qt.ExpandedClientAreaHint` (Qt 6.9+) to draw under the status bar and home indicator; `Theme.safe*` come from `SafeArea`.
- Keychain works in the simulator (second launch restores the session). Secure Enclave is device-only: the simulator uses
  `SoftwareKeyStore`; `SecureEnclaveKeyStore` is compile-checked only (UNVERIFIED on a device).
- ATS finding in section 4 (AVPlayer vs http).
- **Verified in the simulator (iPhone 17, iOS 27.0):** launch screen and icon, login (real server, throwaway user), library with
  covers, series page, Now Playing sheet, playback for 30+ s with position advancing and mini player, Settings, Downloads, EPUB reader,
  background mode in the plist, audio session `Playback/SpokenAudio`.
- **Not verified (needs a device or a person):** lock-screen/Control Center buttons, 15/30 s skip buttons on the lock screen,
  call/Siri interruption, headphone unplug, background suspension and resume, Secure Enclave key, CarPlay (scene compiles only),
  speed command, TTS audio, downloads in the background, VoiceOver, iPad layouts, Dynamic Type.
- `downloads_manager` (`TstManager::cancelDeletesEverything`) segfaults in the macOS ctest run on the build Mac; `src/downloads` and
  `tests/downloads` are untouched by this branch (not investigated).
