# Oriel for iOS: design

Status: design only, written 2026-12-18. Nothing was built. It assumes `docs/mobile/android-design.md` has been carried out first and describes only what differs. Licensing options come from `docs/mobile-plan.md` section 2; this document adds no legal conclusion. Effort is in focused-agent-days, judged, not measured.

## Summary

1. iOS comes after Android and reuses its phone UI (`qml/mobile/**`), the sync fixes and the platform seams. About 85% of the code is shared; iOS-specific code is roughly 1,200 to 1,800 lines of Objective-C++ plus project files.
2. Building and running on the maintainer's own iPhone is possible at any time and has no licensing question. Distributing to others (TestFlight, App Store, AltStore) is gated on one maintainer decision about open-source Qt on Apple's store.
3. Audio: start with the existing `QtAudioOutput` on Qt Multimedia's native Apple backend (AVFoundation), which is what the macOS build already tests. Fall back to an own `AVQueuePlayer` output if the spike shows gaps or stalls in the background.
4. Oriel configures `AVAudioSession` itself: category playback, mode spoken audio, with interruption and route-change handling.
5. Lock screen, Control Center, headsets and cars: `MPNowPlayingInfoCenter` and `MPRemoteCommandCenter`. `src/audio/platform/mac/mediasession_mac.mm` already does this for macOS; iOS shares the file, with `UIImage` for artwork.
6. Background: `UIBackgroundModes` `audio`. No service, no process split. Downloads run in the foreground or while audio plays in v1; `URLSession` background transfers are later.
7. Token in the Keychain, "after first unlock, this device only".
8. CarPlay needs an entitlement that Apple grants per app on request, and a CarPlay scene. Not in v1. Without it, a car still shows Now Playing and its buttons work.
9. Qt 6.12 for iOS targets iOS 18 or later and needs Xcode 16 or later. Qt's iOS binaries are static libraries, which is the centre of the licensing question.
10. About 18 to 31 days after Android v1 (I0 to I4), plus Apple's review time if the store route is chosen.

## Milestones

| # | Milestone | Days | Exit criterion |
|---|---|---|---|
| I0 | Decision, toolchain, spike | 3-5 | Licensing stance recorded in the repo; the app runs on the maintainer's iPhone from Xcode; a book plays 30 min with the screen locked; the five spike questions (section 12) answered |
| I1 | Platform layer | 6-9 | Lock-screen and headset controls, call interruption, route change, Keychain, local-network and http handling, final sync on suspend |
| I2 | UI adaptation | 3-5 | Phone UI correct on iOS: safe areas, back swipe, keyboard, Dynamic Type, VoiceOver pass |
| I3 | Downloads and offline | 3-6 | Downloads complete while the app is in use; files excluded from backup; offline playback and upload afterwards |
| I4 | Distribution | 3-6 (+ review time) | Whatever the decision allows: build-from-source guide, TestFlight, App Store submission or a sideload package |
| later | CarPlay, `URLSession` background downloads, background TTS, widgets and Live Activities, iPad two-page reader | 10-18 | separate decision; CarPlay also needs Apple's approval |

## 1. Product scope

v1 is the Android v1 feature set, with these differences:

- No CarPlay browse UI (entitlement, section 5).
- Downloads do not continue once the app is suspended (section 6).
- Listen (TTS) works with the app on screen and, if the spike confirms it, in the background as a side effect of the audio background mode.
- iPhone first. iPad works through the tablet size classes of the phone shell; iPad-specific polish is later.
- Minimum iOS 18, because Qt 6.12 supports "iOS 18 or higher". Phones that cannot run iOS 18 are excluded. An older Qt would lower the floor but is a different toolchain from desktop and Android; not recommended.

## 2. What is reused from Android

| Area | Reuse | iOS work |
|---|---|---|
| `src/api`, `src/downloads`, `src/reader`, `src/app`, `PlayerController` | 100% | none |
| Sync design (pending store, baseline rule, skew, session reopen) | 100% | none |
| `qml/mobile/**`, adapted components, mock scenes and tests | about 95% | style and gesture adjustments (section 4) |
| `PlatformServices` interface | interface | iOS implementation: keep screen on, safe areas, backup exclusion, open settings |
| `IPlatformMediaSession` with chapter fields | interface | `IosMediaSession`, mostly the existing macOS file |
| `ITokenStore` | interface | `AppleTokenStore` (Keychain) |
| `IAudioOutput` | interface, and `QtAudioOutput` itself if the spike passes | `AvQueueAudioOutput` only as the fallback |
| Java layer, Gradle, manifest, Media3 | 0% | not applicable |
| CMake split of QML lists, `ABP_MOBILE`, mobile `main.cpp` branch | 100% | `if(IOS)` block, `Info.plist`, entitlements, asset catalog |

The Android work that does not carry over is the service and JNI bridge (about a third of the Android-specific effort). The phone UI and the sync work, the two largest parts, carry over whole.

## 3. Audio architecture

### 3.1 Engine

Three candidates behind `IAudioOutput`:

| Option | What | For | Against |
|---|---|---|---|
| 1. `QtAudioOutput`, Qt Multimedia native Apple backend (`QT_MEDIA_BACKEND=darwin`) | Existing code; AVFoundation underneath | No new audio code. The macOS build already runs `tst_qtoutput` against real AVFoundation playback (`docs/build-macos.md`). No FFmpeg in the app | Two-player preload swap for track changes, driven from the Qt event loop; Qt activates the shared `AVAudioSession` itself and warns that other code configuring it "may interfere"; pitch-kept speed is "backend dependent" and untested here; token stays in the stream URL |
| 2. `QtAudioOutput`, Qt Multimedia FFmpeg backend | Same code as Linux | Identical decoding on all platforms | Qt's FFmpeg binaries must be embedded in the app bundle (`qt_add_ios_ffmpeg_libraries`), which adds size and one more licence surface on the platform where licensing is already the hard part |
| 3. `AvQueueAudioOutput` (new, Objective-C++, `AVQueuePlayer`) | Own back end, like Media3 on Android | Gapless queue handled by the system, full control of the audio session, pitch algorithm chosen explicitly for speech, no Qt Multimedia in the iOS app at all | 400 to 600 new lines and a device-only test surface |

Recommendation: option 1 first, decided by the I0 spike; option 3 as the prepared fallback (adds 4 to 6 days). Option 2 is not recommended.

Why this differs from Android, where the native engine is recommended outright: on Android the operating system requires a service and a media session that Qt cannot provide, and Qt blocks its event loop in the background. On iOS the background model is "the app keeps running while it plays audio", the app's run loop is the main run loop, and the same Apple frameworks are already in use on macOS. The cheap path has a real chance of being sufficient.

Whether the official Qt iOS binaries allow linking only the native backend plugin and leaving FFmpeg out is not clear from the docs: the Qt Multimedia Apple page says FFmpeg libraries must be provided at link time for FFmpeg-enabled builds, and that deploying without FFmpeg means building Qt Multimedia yourself. Qt for iOS links plugins statically, so excluding the FFmpeg plugin from the link may be enough. Spike question 2. If it is not possible without a custom Qt build, option 3 becomes the recommendation, because it removes Qt Multimedia from the iOS app entirely.

### 3.2 Audio session

Oriel owns the configuration, in one Objective-C++ file (`src/audio/platform/ios/audiosession_ios.mm`):

- Category `AVAudioSessionCategoryPlayback`, mode `AVAudioSessionModeSpokenAudio`. Spoken-audio mode makes other apps' prompts (navigation, for example) pause Oriel instead of talking over it at reduced volume, which is what an audiobook needs.
- Activated when playback starts, deactivated (with the notify-others option) when the book is stopped.
- Set after Qt Multimedia has done its own setup, and re-applied when playback starts, because Qt also touches the shared session (Qt's warning, section 3.1). Spike question 3 checks that the category survives a track change.
- `AVAudioSessionInterruptionNotification`: "began" maps to the existing buffering state when the interruption is transient, as on Android (no listened time accrues); "ended" with the should-resume option resumes; "ended" without it becomes a normal pause with a sync.
- `AVAudioSessionRouteChangeNotification` with reason "old device unavailable" (headphones unplugged, Bluetooth gone): pause.
- Media-services-reset notification: rebuild the player and restore the position.

### 3.3 Background

- `UIBackgroundModes` contains `audio` in `Info.plist`. While audio plays, the app keeps running with the screen locked, including its Qt timers and network requests, so `PlayerController`'s sync and sleep timer work unchanged. This is expected from how the audio background mode works, not verified with Qt; spike question 1.
- When playback pauses in the background, iOS suspends the app within seconds to minutes. Therefore: every pause writes the pending store and sends its sync inside a `beginBackgroundTaskWithExpirationHandler` window; the application-state change to inactive and background does the same. Nothing may depend on a timer firing after a pause.
- A long pause ends the session. Pressing play on the lock screen later still reaches the app through `MPRemoteCommandCenter` if iOS has kept it in memory; if the app was terminated, the lock-screen entry is gone and the user opens the app. This is normal iOS behaviour for audio apps.
- Sleep timer: runs while audio plays, so it completes. The fade uses the output volume as on desktop.
- No silent-audio tricks to stay alive. Apple rejects them and they drain the battery.

### 3.4 Now Playing and remote commands

`IosMediaSession : IPlatformMediaSession`, sharing `mediasession_mac.mm` under `#if TARGET_OS_IOS` for the artwork type (`UIImage` instead of `NSImage`) and dropping the AppKit link.

- `MPNowPlayingInfoCenter`: title is the chapter title, artist the author, album the book title, duration and elapsed time for the current chapter (same choice as Android, section 4.5 of the Android design), playback rate, chapter number and count, artwork from `CoverCache`.
- `MPRemoteCommandCenter`: play, pause, toggle; skip backward and skip forward with their preferred intervals set from `Prefs.skipBack` and `Prefs.skipForward` (the lock screen then shows the skip buttons with those numbers); change playback position (scrubbing on the lock screen); next and previous track, which are what a headset double and triple press and most car buttons send, mapped by the same setting as on Android (skip by default, chapter as the alternative); change playback rate with the supported rates from `Prefs.rates`.
- The macOS implementation leaves the rate command disabled; enable it on iOS, where the lock screen and CarPlay can show a speed control.

### 3.5 Formats and auth

AVFoundation plays mp3, AAC in m4a and m4b, ALAC, and flac; it does not play Ogg Vorbis, and Opus only in some containers. Audiobookshelf libraries are overwhelmingly mp3 and m4b. For an unsupported file v1 shows a clear error; the fix is to stop sending `forceDirectPlay` for that item so the server transcodes to HLS, which AVFoundation handles natively. HLS segment requests would not carry the query token (`docs/api-notes.md`), so that path needs the session-scoped public track URLs or request headers and is its own small task.

Stream URLs keep `?token=` on iOS with option 1, as on desktop. With option 3, sending an `Authorization` header instead depends on an asset option that is widely used but not part of Apple's documented API; treat it as not available and keep the query token unless a documented route is found.

## 4. UI differences from Android

The phone shell is the same QML. Differences are confined to `Theme` tokens and a handful of conditionals on `Qt.platform.os`.

- Style: Quick Controls `Basic` plus `Theme`, as on Android. The Quick Controls iOS style is not used: it would change control shapes and bring the "does not support customization" limits already seen with the macOS style.
- Back: there is no system back button. Every pushed page has a back chevron in the top bar, and a swipe from the left edge pops the stack. The reader's swipe-to-turn must not start in the left 20 pt edge strip, so the two do not collide.
- Tab bar at the bottom with the home-indicator inset; sheets respect the bottom safe area; the top bar clears the Dynamic Island. Insets come from Qt's safe-area support or from `PlatformServices`.
- Targets 44 x 44 pt minimum (Android uses 48 dp); the `Theme.touchMin` token carries the difference.
- Text size: follow Dynamic Type if Qt maps it into the application font (spike question 4); otherwise an in-app text-size setting for the chrome, and the reader keeps its own font size either way.
- Keyboard: the sign-in form scrolls above the keyboard; Return moves to the next field and submits on the last.
- No hardware volume handling; no in-app volume. An AirPlay route button on Now Playing is later.
- Haptics: none in v1.
- VoiceOver: the `Accessible` work from Android (roles, press actions, slider actions, `pageText`) is what Qt maps to UIAccessibility. A VoiceOver pass on the device is part of I2.

Reader: identical behaviour and tap zones. "Keep screen on" uses the idle-timer flag through `PlatformServices`. TTS uses Qt TextToSpeech's Apple engine (AVFoundation speech); pause and resume capability is decided at run time as today. Whether speech continues in the background under the audio background mode is spike question 5; if it does, the same `IosMediaSession` shows play and pause for it.

## 5. CarPlay

- A CarPlay app of any kind needs an entitlement matching its category; for audio it is `com.apple.developer.carplay-audio`. It is requested from Apple through a form, Apple reviews the request and, if approved, adds the capability to the developer account. Developers report long waits and unanswered requests (Apple developer forum threads). It cannot be self-enabled.
- The app must then provide a CarPlay scene (`CPTemplateApplicationSceneDelegate`) and build its UI from Apple's templates (list, tab bar, Now Playing). That requires the scene-based app lifecycle next to Qt's own application delegate; whether Qt 6.12 on iOS coexists with an extra scene delegate is unknown and needs its own spike.
- The browse content needs the library without the QML UI, which is the same "headless catalog" need as Android Auto. If the Android headless work has been done, its catalog snapshot can feed CarPlay's list templates.
- Without the entitlement: audio still plays through the car, the car's Now Playing screen shows what `MPNowPlayingInfoCenter` publishes, and steering-wheel and screen buttons arrive through `MPRemoteCommandCenter`. Oriel just has no icon or browse screen on the CarPlay home screen. This is the expected behaviour for any audio app and should be confirmed in a car or the CarPlay simulator during I1.
- Plan: not in v1. Request the entitlement only once the app is on TestFlight or the store, since Apple reviews the request against a real app.

## 6. Storage and downloads

- Location: app sandbox, `QStandardPaths::AppDataLocation`. Downloads are re-creatable, so each book directory is marked excluded from backup (`NSURLIsExcludedFromBackupKey`) through `PlatformServices`; otherwise they bloat iCloud backups and Apple's review guidelines object.
- v1 engine: the unchanged `DownloadManager`. It runs while the app is on screen and while audio plays. Starting a download wraps it in a background task so a short trip to another app does not kill it; after that grace period iOS suspends the app and the download pauses, then resumes (Range, `.part`) when the user returns. The Downloads page says so in one line: "Downloads continue while Oriel is open".
- Later: an `IBackgroundTransfer` seam behind `DownloadManager` with an implementation on a `URLSession` background configuration, so the system finishes downloads while the app is suspended. This is real work (the system owns the transfer, the app is relaunched to collect files) and is not needed for a first release.
- Wi-Fi only by default, as on Android.
- "Low storage" handling as on Android; iOS may purge the caches directory, so downloads must not live under `CacheLocation` (they do not).

## 7. Sign-in, Keychain, network permissions

- `AppleTokenStore : ITokenStore`: generic-password items in the Keychain, service `oriel`, same account strings as desktop, accessibility `kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly`. "After first unlock" matters because sync runs with the phone locked; "this device only" keeps the token out of backups and device transfers. About 100 lines, and it could replace QtKeychain on macOS later. Using QtKeychain on iOS is the alternative: it supports iOS, but would need a static cross-build and its default accessibility fails while the device is locked unless changed (`docs/mobile-plan.md` section 5).
- Local network: iOS asks the user before an app may reach LAN hosts. `NSLocalNetworkUsageDescription` (already present for macOS) must explain it: "Oriel connects to the Audiobookshelf server on your network." If the user refuses, connections to LAN servers fail in ways that look like "server unreachable"; the login error for an unreachable private address therefore adds "Check that Oriel is allowed under Settings, Privacy, Local Network".
- Plain http and App Transport Security: Qt's own networking is not subject to ATS (`docs/build-macos.md` notes this for macOS), but audio played through AVFoundation is. An `http://` LAN server therefore needs an ATS exception in `Info.plist`. `NSAllowsLocalNetworking` covers local addresses; a plain-http server on a public address would need the broad `NSAllowsArbitraryLoads`, which App Review asks to be justified. Recommendation: allow local networking only, and tell users with a public server to use https. That is also the honest security position.
- Private CAs: a CA profile installed and trusted on the phone is honoured by AVFoundation. Whether Qt's TLS backend on iOS (Secure Transport) uses the same trust store is expected but unverified.
- Sign-out removes the Keychain item. Keychain items survive app deletion on iOS; first launch after a reinstall must therefore treat a token without a stored server address as stale and delete it.

## 8. Sync

Identical to Android (section 8 of the Android design). Two iOS-specific rules:

- Every transition to the background flushes the pending store and sends one sync inside a background task, because suspension can follow at once.
- The one-minute retry of unsent positions only runs while the app runs. On next launch and on returning to the foreground, the pending store is uploaded first, before the UI trusts server progress.

## 9. Distribution and licensing

### 9.1 The decision the maintainer must make

Facts, with their sources in `docs/mobile-plan.md` section 2:

- Qt is used under LGPL-3.0. Qt's official iOS binaries are static libraries (a Qt blog post about Qt 6.12 on iOS says Qt ships as static libraries there; the Qt for iOS page does not state it either way).
- The Qt Company's obligations page says the LGPL requires that a user can relink and run the modified result, that static linking may bring the application under the LGPL, and that online application stores "may have rules that are in conflict with LGPL". It offers commercial licences as the route for store distribution.
- Apple's store terms and GPL-family licences have conflicted before (VLC, 2011).
- No current statement from Apple or The Qt Company settles "MIT app, LGPL Qt, App Store" (none found in December 2026).
- Oriel is MIT and public, so source, object files and build steps can be published at no cost.

Options (letters as in `docs/mobile-plan.md`, with one addition):

| Option | Meaning | Cost and exposure |
|---|---|---|
| A | No iOS distribution | None. iPhone users are not served |
| B | Source only: a documented Xcode build; each user signs with their own Apple ID | No store, no distribution by the project. Free Apple IDs give 7-day installs |
| B2 | Publish an unsigned `.ipa` with each release for sideloading tools (AltStore, SideStore) | The project distributes a binary outside the store; users re-sign every 7 days with a free Apple ID. The LGPL obligations apply to that binary as to any other; Apple's store terms do not |
| C | EU alternative marketplace | Notarisation by Apple, marketplace approval, EU only |
| D | App Store and TestFlight with open-source Qt, static, plus published object files and relink instructions | $0 beyond the existing membership. The exposure is the maintainer's: rejection, later removal, or a licence position that turns out wrong |
| D2 | As D, but with Qt built as dynamic frameworks embedded in the app | One forum report of a working dynamic build with Qt 6.10.3; not an official configuration. Needs a self-built Qt for iOS. Brings the technical shape closer to desktop ("Qt as separate libraries") but does not answer whether Apple's terms and the LGPL fit together |
| E | Commercial Qt licence | The Qt Company's supported route; price not public, likely thousands per year (`docs/mobile-plan.md`) |
| F | Relicense Oriel to GPL with an App Store exception | Changes the project's licence; does not remove the Apple question |
| G | A native Swift app sharing only the server protocol | No Qt question; a second codebase |

What the maintainer decides: which of these Oriel does, and that decision is written into `docs/licensing.md` before any binary leaves the maintainer's machine. This document recommends a sequence, not a legal position:

1. Now: I0 on the maintainer's own phone (a personal build is not distribution).
2. Send The Qt Company a written question: is an MIT-licensed, source-available app using LGPL Qt, statically linked, with object files and relink instructions published, acceptable to them on the App Store? The answer is free and would be the first current statement.
3. Ship B with the first iOS milestone. It carries no store question.
4. Choose between B2, D and D2 after the answer, and record it. E and G stay as fallbacks if the answer is no and iOS matters enough.

TestFlight is Apple distribution like the store. Whatever applies to D applies to TestFlight builds given to other people. A TestFlight build used only by the maintainer's own account is closer to a personal build; that distinction is the maintainer's call, not this document's.

### 9.2 Apple Developer account

The maintainer already signs the macOS build with a Developer ID from an existing team (`docs/build-macos.md` describes the flow; the team id is not repeated here). What that implies and what is still needed:

- Developer ID certificates are only issued to members of the paid Apple Developer Program, so a paid membership exists or existed. The same membership covers iOS development, TestFlight and the App Store; there is no separate iOS programme. $99 per year.
- Confirm the membership is current. Developer ID-signed Mac apps keep working after a membership lapses, so a working macOS signature does not prove it.
- Still to do in the developer account, by the account holder: accept the current agreements in App Store Connect; register an explicit App ID (bundle id) for iOS; create an Apple Development certificate and, for store or TestFlight, an Apple Distribution certificate (Xcode's automatic signing can do both); register the test iPhone's device id for development builds.
- For TestFlight or the store: an app record in App Store Connect, the privacy answers (Oriel collects nothing; credentials go to the user's own server), the export-compliance answer (standard HTTPS only; `ITSAppUsesNonExemptEncryption` set to false in `Info.plist`), an age rating, screenshots. A free app needs no paid-apps agreement, bank or tax forms.
- No StoreKit: the app has no purchases, subscriptions or ads, so there is no in-app purchase code, no receipt validation and nothing for review to test there.
- Privacy manifest: Apple requires apps to declare their use of certain system APIs (file timestamps, disk space, user defaults). Qt uses some of them. Whether Qt 6.12 ships its own privacy manifests for its static libraries is unverified; if not, Oriel's `PrivacyInfo.xcprivacy` must cover them. Check in I4.
- The bundle id is permanent once an app record exists. `org.oriel.client` is the current macOS id, flagged in the repo as provisional. Decide it together with the Android application id (open decision in `docs/mobile/README.md`).
- TestFlight facts: internal testers (members of the team in App Store Connect, up to 100) get builds without review; external testers (up to 10,000) need Beta App Review for the first build of a version; builds expire after 90 days.
- App Review points likely to come up: the app is unusable without the user's own server (provide a demo server login in the review notes, or it will be rejected as "cannot be reviewed"); the audio background mode must be visibly used; the local-network and any ATS exception must be explained.

### 9.3 Sideloading as the fallback

- With a paid membership the maintainer's own devices get development builds valid for one year, and up to 100 registered devices per year can receive ad hoc builds. That is enough for the maintainer and a few testers, with device ids collected by hand.
- AltStore and SideStore re-sign an `.ipa` with the user's own Apple ID; with a free Apple ID the install lasts 7 days and is limited to three apps. The project would publish the `.ipa` (option B2).
- AltStore PAL and other EU marketplaces are option C.

## 10. Build

### Host

The existing Mac build host that produces the macOS dmg can build iOS, with additions:

- Full Xcode (16 or later, with the iOS 18 or later SDK and the iOS platform component), not only the command-line tools. Check what is installed on the host first: the macOS build works with Homebrew Qt and may never have needed full Xcode.
- The Qt 6.12 iOS kit from the Qt online installer or `aqt` (iOS kits are available on macOS hosts), plus the matching macOS host Qt for `QT_HOST_PATH`. Homebrew's Qt has no iOS kit.
- Signing identities live in that Mac's login keychain. Builds that sign must run in a logged-in session, and certificate and profile management is done by the maintainer, not by an agent.

### Project

- `qt-cmake -G Xcode` from the iOS kit generates the Xcode project; `xcodebuild` builds it. A new preset `ios` in `CMakePresets.json`.
- `if(IOS)` in `CMakeLists.txt`: `packaging/ios/Info.plist.in` (bundle id, version, `UIBackgroundModes` audio, `NSLocalNetworkUsageDescription`, ATS local networking, supported orientations, `ITSAppUsesNonExemptEncryption`), `packaging/ios/Oriel.entitlements`, an asset catalog with the app icon, launch screen.
- `src/audio/CMakeLists.txt`: today `if(APPLE AND NOT IOS)` adds the macOS media session and links AppKit. Add an `IOS` branch that compiles the shared `.mm` with the MediaPlayer, AVFAudio and UIKit frameworks and defines `ABP_HAVE_IOS_MEDIASESSION`; return it from `createPlatformMediaSession()`.
- Tests are not built for iOS (`ABP_BUILD_TESTS=OFF`). The logic runs in the macOS and Linux test jobs.
- If the App Store route (D) is taken with static Qt, the release job also archives Oriel's object files and a relink script next to the source tag. If D2 is taken, the release needs a reproducible recipe for building Qt for iOS as frameworks.
- App size: static Qt is linked into one binary, and unused code is stripped. Expect 30 to 45 MB installed without FFmpeg (estimate).

### CI

A macOS runner can build the iOS target unsigned (simulator, `x86_64` per Qt's simulator note, or device with signing disabled) to catch compile breaks. It cannot run on a phone, sign or upload. Add it only after I1, when the iOS build is stable; the existing workflow has never run, so it is not the first thing to lean on.

## 11. Testing

Automated:

- Shared logic: the existing suites on Linux and macOS.
- `mediasession_mac.mm` shared code: `tests/audio/tst_macmediasession.mm` already checks metadata, rate, elapsed time and command enablement against the real frameworks on macOS; the shared parts stay covered there.
- Mock UI renders with an iOS variant of the scenes (safe-area insets of a notched phone, 44 pt targets) on Linux.
- iOS Simulator on the Mac: launch, sign in against a mock server, navigate, screenshots (`xcrun simctl io booted screenshot`). The simulator plays audio but does not reproduce interruptions, Bluetooth, real suspension timing or Keychain accessibility while locked.

Real-device checklist (the Android checklist, with these replacements and additions):

1. Lock screen and Control Center: skip buttons show the configured seconds; scrubbing works; artwork shows.
2. Phone call, Siri, an alarm, a navigation prompt from Maps: pause and resume rules of section 3.2.
3. AirPods: play/pause, double and triple press, removing one earbud, switching to another device and back.
4. Car: Bluetooth and CarPlay without the entitlement: Now Playing, steering-wheel buttons.
5. Lock the phone for 2 hours of playback across several files: no gap or stall at file changes (the main risk of engine option 1).
6. Pause in the background, wait 10 minutes, resume from the lock screen. Wait overnight and try again.
7. Refuse the local-network permission, then sign in to a LAN server: the error explains it.
8. Lock the phone immediately after pausing: the server has the position (final sync inside the background task).
9. Start a download, switch apps for a minute, come back: it continued or resumed.
10. Reboot, do not unlock, then unlock and open: the token is read (Keychain accessibility).
11. Delete and reinstall the app: no stale sign-in.
12. VoiceOver pass; largest Dynamic Type size; dark mode; rotation; iPad if available.
13. Speed 1.5x and 2.5x by ear: pitch kept, no warble.

## 12. Spike questions for I0

1. Does `PlayerController` keep ticking, syncing and switching files with the screen locked for 30 minutes under the audio background mode?
2. Can the official Qt 6.12 iOS binaries link the native Apple media backend without embedding FFmpeg?
3. Does Oriel's `AVAudioSession` category and mode survive Qt Multimedia's own session handling across play, pause and track changes?
4. Does Dynamic Type reach `Qt.application.font`, and does `SystemPalette` follow iOS light and dark with the `Basic` style?
5. Does Qt TextToSpeech keep speaking, sentence after sentence, with the screen locked?

Failing 1 or 3 moves the engine to option 3. Failing 2 does the same unless a custom Qt build is acceptable.

## 13. Risks

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R1 | The licensing question has no acceptable answer, or the store removes the app later | Unknown | High: no public iOS distribution | Decision recorded before distribution; written question to The Qt Company; B always works; E and G as fallbacks |
| R2 | `QtAudioOutput` on iOS stalls or gaps in the background | Medium | High | I0 spike; `AvQueueAudioOutput` fallback budgeted |
| R3 | Audio-session conflicts between Qt Multimedia and Oriel's configuration | Medium | Medium | Re-apply on play; option 3 removes Qt Multimedia |
| R4 | App Review rejects for reasons unrelated to licensing (needs a demo server, ATS exception, background mode) | Medium | Low | Review notes with a demo login; local-networking exception only |
| R5 | Suspension loses the last position | Low after the pending store | Medium | Write-then-send on every pause and state change, inside a background task |
| R6 | iOS 18 minimum excludes older phones, including possibly the maintainer's | Low | Medium | Check the test phone before I0 |
| R7 | No iPhone or no current membership available for testing | Unknown | High | Confirm before scheduling I0 (open decision) |
| R8 | Static Qt and privacy-manifest or symbol issues at upload | Low | Low | Found at the first TestFlight upload; fix in I4 |
| R9 | CarPlay entitlement never granted | Medium | Low | Not planned for v1; Now Playing works without it |

## 14. Assumptions and unverified points

- The audio background mode keeps Qt's timers and networking alive while playing (expected from how iOS treats a playing app; spike question 1).
- A car's Now Playing works without the CarPlay entitlement (general platform knowledge and a third-party reference; Apple's CarPlay documentation page could not be fetched on 2026-12-18).
- The CarPlay entitlement process and key name (search summary of Apple's documentation and forum threads, not the page itself).
- Qt for iOS binaries are static (Qt blog, via search summary); a dynamic build is one user's forum report.
- AVFoundation's format list, ATS behaviour for media, Keychain persistence across reinstall, TestFlight limits and the ad hoc device limit are from platform knowledge, not fetched pages.
- Developer ID certificates require a paid membership (Apple support pages, via search summary). That one membership covers iOS and TestFlight is standard but was not confirmed from a page that says so in one sentence.
- Qt 6.12 iOS requirements (iOS 18 or later, Xcode 16 or later) and the Qt Multimedia Apple notes (shared audio session warning, FFmpeg embedding) were read from the Qt 6.12 documentation on 2026-12-18.
- Effort and size numbers are estimates.
