# Mobile plan: Android and iOS

> Design documents now live in [docs/mobile/](mobile/README.md) (written 2026-12-18). This file stays as the research, licensing and market background. Where the two differ, `docs/mobile/` wins:
> - Section 4 and decision 2 recommended spiking `QtAudioOutput` on Android first. The design recommends Media3 (ExoPlayer in a `MediaLibraryService`) from the start; see `mobile/android-design.md` section 5.
> - Section 5 planned to cross-build QtKeychain. The design uses small Keystore and Keychain stores behind `ITokenStore` instead.
> - Section 10's phases and estimates are replaced by milestones A0 to A6 and I0 to I4.

Status: plan only, written 2026-12-17. Nothing in the repo was built or changed to produce it. Effort numbers are the author's judgement in focused-agent-days (one agent working a full day, no waiting on hardware), not measured. Anything not confirmed from a source is marked UNVERIFIED. This is not legal advice.

## 1. Recommendation

1. Finish desktop (in progress). Do not start mobile UI until the desktop contract (`PlayerController`, `Session`, `LibraryModel`, `DownloadsController`) stops moving.
2. Android first. It has no store-licence conflict, a Linux build machine does the builds, and the maintainer has a phone and already uses the official app, so they can dogfood.
3. iOS is gated on one maintainer decision (section 2). Until it is made, the only iOS path is "maintainer builds from source in Xcode onto their own phone".
4. Do a 3-day spike before committing to Phase 1: a Qt 6.12 Android build of the existing app that plays one book in the background with the screen off. That answers the largest technical unknown (section 4).

## 2. Licensing finding (read first)

Short version: Android is fine. For the iOS App Store there is no authoritative answer for "MIT app + open-source Qt", and the evidence leans towards "possible in practice, contested in theory, and explicitly warned against by The Qt Company".

What the sources say:

- The Qt Company's own obligations page says LGPLv3 requires the user to be able to relink and run the relinked binary ("sufficient installation information"), that static linking may pull the app under LGPL, and that "some means of distribution, such as online application stores, may have rules that are in conflict with LGPL", which cannot then be used with the LGPL option. It also notes some Qt parts are GPL-only. https://www.qt.io/development/open-source-lgpl-obligations
- Qt's FAQ says its commercial licences allow publishing to the Apple App Store, including stores that require static linking (seen only through a search-result snippet; the FAQ page itself returned 404 when fetched, so UNVERIFIED at source). https://www.qt.io/faq/2.15.-do-the-qt-commercial-licenses-allow-for-easy-publishing-to-the-apple-app-store
- A Qt wiki page says static linking under LGPL is untested in court and "a matter of risk"; it says commercial is "typically the easiest solution". The page itself says it is "really really old". https://wiki.qt.io/Licensing-talk-about-mobile-platforms
- Community workaround: ship the app's object files so others can relink (2018 and 2014 Qt mailing-list replies; not Qt Company policy, no Apple review outcome reported). https://lists.qt-project.org/pipermail/interest/2018-May/030046.html and https://lists.qt-project.org/pipermail/development/2014-July/017532.html (a reply there says submitting Qt apps to the App Store "is officially supported by Qt").
- The second, separate conflict is GPL-family licences versus Apple's terms. VLC for iOS was pulled in January 2011 after a developer's copyright complaint; the FSF's counsel held that App Store terms restrict users, which breaches the GPL. https://www.macstories.net/?p=12826 and https://www.techspot.com/news/41908-apple-removes-vlc-app-from-app-store-gpl-to-blame.html. Projects that want store distribution add an explicit "additional permission" (Signal's libsignal exception, KDE Connect iOS, Mosh). https://open.windriver.com/info/uni-license-list/licenses/signal-gpl-3.0-exception.html and https://lxr.kde.org/source/network/kdeconnect-ios/License.md. A QGIS-related thread shows QField (a GPL app) on the App Store, with participants disputing whether that is allowed. https://lists.osgeo.org/pipermail/incubator/2023-April/004654.html
- No current (2025-2026) Apple or Qt statement on this was found. The newest relevant material is from 2018-2023.

Why this probably matters less for us than for a closed app (inference, not a source): our app is already open source, so the "provide object files/source and build steps so anyone can relink" obligation is cheap. The unresolved part is Apple's own terms and Qt's statement that stores may conflict, not our code.

Options, with cost of each:

| Option | What it means | Cost / risk |
|---|---|---|
| A. Android-only first | No iOS store | No licence conflict on Play or F-Droid-style repos (dynamic Qt .so inside the APK). Misses iPhone users. |
| B. iOS from source only | README documents `qt-cmake` + Xcode; the maintainer or users sign with their own cert | Free account: 7-day profiles, 3 apps/device (https://developer.apple.com/support/compare-memberships/). No store review. Low reach. |
| C. AltStore/SideStore, or EU alternative marketplace | Self-hosted source/marketplace | Apple still notarises alternatively distributed apps; marketplace operation needs Apple authorisation and a financial-stability check (https://developer.apple.com/support/apps-in-the-eu/). Free-app fee treatment UNVERIFIED. EU only for marketplaces. |
| D. App Store, open-source Qt, statically linked, object files published | Submit and see | Legal risk is the maintainer's. Cheap to try ($99/yr), but a rejection or later takedown is possible, and The Qt Company's page says this route may not be usable. |
| E. App Store with a commercial Qt licence | Qt Company's supported path | Prices are not published. A third-party procurement site estimates Small Business desktop at roughly $4-6k per developer per year, +30-50% with mobile (https://www.vendr.com/marketplace/qt, estimate only). Eligibility for a free hobby app is doubtful. Likely out of budget for a free app. |
| F. Relicense app GPLv3 + add an App Store additional permission (Signal-style) | Changes "MIT" | Does not remove Apple-vs-GPL doubt, adds a permission clause, and drops the MIT goal. Not recommended unless the maintainer wants it for other reasons. |
| G. Leave Qt on iOS | Native SwiftUI iOS app sharing only the ABS API spec | Removes the Qt question entirely, but is a second codebase (about 30-60 extra days) and contradicts "one codebase". Worth keeping as the fallback if D is rejected. |

Practical order: A now, B documented as soon as Android works, then try D only after the maintainer accepts the risk in writing in the repo (decision 1). Ask The Qt Company in writing whether LGPL Qt on iOS with published object files is acceptable; that is free and gives the first current statement.

Also check module licences: this app uses Core, Gui, Network, Qml, Quick, QuickControls2, Multimedia. Qt's page says some modules are GPL-only; confirm none of the linked ones, including the FFmpeg that Qt bundles, are (UNVERIFIED for 6.12). Qt's iOS FFmpeg libraries are supplied by the installer and added with `qt_add_ios_ffmpeg_libraries()` (https://doc.qt.io/qt-6/qtmultimedia-apple.html); their licence flavour must be checked, the existing `THIRD-PARTY-NOTICES.md` already warns about GPL-FFmpeg builds.

## 3. Toolchain facts (Qt 6.12)

- Android prerequisites page for the current Qt (fetched as 6.12): JDK 21+, NDK 30.0.16248370, `platforms;android-37`, `build-tools;37.0.0`. https://doc.qt.io/qt-6/android-configure-dev-environment.html. A search summary of an older page showed NDK 27.2.12479018 and android-36, so the numbers moved between releases; confirm against the 6.12 page on the day.
- Linux build machine today (checked, read-only): JDK 21 per brief; `~/Android/Sdk` has platforms android-36 and 36.1, build-tools 35.0.0 and 36.1.0, emulator, system-images, but **no `ndk/` directory** and no platform 37. No Qt Android kit was found under `~/Qt`. So that machine needs: NDK 30 (Qt's pinned one), platform 37 + build-tools 37, and the Qt 6.12 Android kits.
- Getting kits: Qt online installer, or `aqt`. aqt documents Android installs on all hosts since Qt 6.7 and iOS on macOS hosts only; whether 6.12 arches are listed is UNVERIFIED, run `aqt list-qt` first. https://aqtinstall.readthedocs.io/en/latest/getting_started.html
- iOS: Xcode 16 (iOS 18 SDK) or newer, target iOS 18+, `qt-cmake` from the iOS kit generates an `.xcodeproj`; Apple Developer membership is needed for devices and publishing. This means a 6.12 iOS build excludes phones that cannot run iOS 18. https://doc.qt.io/qt-6/ios.html
- Quick Controls styles: Android defaults to Material, iOS to the iOS style; Basic is light and available everywhere; Material and Universal cost more resources than Basic. https://doc.qt.io/qt-6/qtquickcontrols-styles.html. Our design rule (own glyphs, system palette) fits Basic + our own `Theme`, not Material, which is the "generic" look the maintainer dislikes.
- Android packaging: AAB for Play (Play signs APKs), APK for local installs; custom Java/Kotlin, manifest and Gradle go in `QT_ANDROID_PACKAGE_SOURCE_DIR`. https://doc.qt.io/qt-6/deployment-android.html
- Play requires 16 KB page-size support for new targets; fixed in Qt 6.9.3 and later, so 6.12 is fine. https://www.qt.io/blog/android-15-and-16-support
- Pitch-preserving speed (core audiobook need): `QMediaPlayer::pitchCompensationAvailability` exists since Qt 6.10, with backend-dependent behaviour; forum reports of pitch shift with rate on the FFmpeg backend predate it. Must be tested on both phones. https://doc.qt.io/qt-6/qmediaplayer.html
- Qt Multimedia: FFmpeg is the default backend on Android since 6.7 and the old MediaCodec backend is deprecated; on Apple platforms a native backend can be selected with `QT_MEDIA_BACKEND=darwin`. https://doc.qt.io/qt-6.11/qtmultimedia-index.html

## 4. Background audio and OS media controls

What Qt does not give us (no source shows any Qt API for it; an open feature request exists, QTBUG-134659, reported against 6.10, https://qt-project.atlassian.net//browse/QTBUG-134659, contents not read):

| Concern | Android | iOS |
|---|---|---|
| Keep playing with screen off | Foreground service with `foregroundServiceType="mediaPlayback"` and `FOREGROUND_SERVICE_MEDIA_PLAYBACK`, declared in the manifest and in Play Console (https://developer.android.com/develop/background-work/services/fgs/service-types). Qt services in the same process can call back into C++ (https://doc.qt.io/qt-6/android-services.html). | `UIBackgroundModes` = `audio` in Info.plist and `AVAudioSession` category playback. Qt activates the shared session itself and warns that other code touching it may interfere (https://doc.qt.io/qt-6/qtmultimedia-apple.html), so category must be set after Qt does, tested on device. |
| Lock screen / notification / headset buttons | `MediaSession` + `MediaStyle` notification, written in Java/Kotlin (Media3 or framework API), pointed to by a JNI bridge. Android's own guidance is a `MediaSessionService` (https://developer.android.com/media/media3/session/background-playback). | `MPNowPlayingInfoCenter` + `MPRemoteCommandCenter`. Our `mediasession_mac.mm` already uses these; only the `NSImage`/AppKit artwork code needs a `UIImage` variant. |
| Interruptions (calls, other apps) | Audio focus requests and loss handling: not provided by Qt as far as found (no QTBUG for it found; UNVERIFIED), so own Java code must pause on loss and optionally duck. | Interruption notifications (pause on began, resume if `shouldResume`), native Obj-C++. Apple docs page body could not be fetched, so this is from general knowledge, UNVERIFIED here. |
| Doze / battery | Doze suspends network and ignores wake locks, but an app with a foreground service is not placed in App Standby (https://developer.android.com/training/monitoring-device-state/doze-standby). WorkManager is deferred in Doze, so it is not a download engine while the phone sleeps. | Suspension when not playing; progress sync must fire on `applicationStateChanged`. |

Precedent: KDE's Maui app vvave carries a Java `QMediaSessionManager` for exactly this on a Qt app (file located via search; contents not read, UNVERIFIED what it covers). https://lxr.kde.org/source/maui/vvave/android_files/src/mediasession/QMediaSessionManager.java. No complete Qt/QML audiobook app with background playback on both OSes was found.

Design decision for Android (decision 4): (a) keep `QtAudioOutput` (QMediaPlayer + FFmpeg) and add a Java service that only owns notification, MediaSession and audio focus, or (b) implement a second `IAudioOutput` in Java on Media3/ExoPlayer, which brings focus, notification, wake handling and `playbackParameters` pitch-preserving speed for free. `src/audio/audiooutput.h` is already a narrow interface, so (b) is cheap to try. Recommendation: spike (a); switch to (b) if the spike shows pitch, focus or process-death problems.

Formats: ABS gives chapters in the item JSON, so m4b chapters do not depend on the decoder (our `ChapterModel` already uses the server's list). Multi-file mp3 sets and direct file playback go through FFmpeg and should work; HLS playback in Qt's bundled FFmpeg on mobile was not verifiable (UNVERIFIED), and ABS only uses HLS for transcoding, so test with `forceTranscode` early. On iOS the darwin backend gets AVPlayer, which handles HLS natively, at the cost of a different backend than desktop (decision 4 also covers this).

## 5. Libraries, storage, downloads

- QtKeychain: README says Android Keystore and iOS Keychain are supported; on iOS a job while the device is locked fails with `KeychainLocked` unless `Job::setAppleKeychainAccessibility()` is set, which matters for background sync with the phone locked. No Android/iOS CMake notes in the README, so cross-building it is work (Modified BSD). https://github.com/frankosterfeld/qtkeychain. `find_package(Qt6Keychain REQUIRED)` in `src/api/CMakeLists.txt` must become a cross-built dependency (FetchContent or a pinned submodule).
- Storage: `QStandardPaths::AppDataLocation` resolves to app-private storage on both OSes, so downloads need no storage permission and scoped storage is not a problem; they vanish on uninstall. On iOS they should be excluded from iCloud backup (needs a small Obj-C++ call; general Apple guidance, UNVERIFIED here). Free-space: `QStorageInfo` is used already; behaviour on mobile to be tested.
- Cleartext HTTP: many ABS users run `http://<lan-ip>:13378`. Android blocks cleartext by default for modern targets and iOS App Transport Security blocks it too, and iOS asks for a local-network permission. Both need explicit manifest/Info.plist settings and a visible warning in `LoginView`. Platform-documentation knowledge, UNVERIFIED in this research.
- Background downloads: `DownloadManager` uses `QNetworkAccessManager` and dies with the process. Android: run it inside a `dataSync` foreground service (do not rely on WorkManager, see Doze above). iOS: real background transfer needs `URLSession` background configuration, native Obj-C++ outside Qt; a v1 that downloads only while the app is foreground or playing is acceptable.

## 6. Market check (facts only)

| Client | Platform | Price / licence | Note |
|---|---|---|---|
| Official ABS app | Android (Play, beta), iOS (TestFlight, beta full at time of reading) | Free; licence not stated in README (a third-party listing says GPL-3.0) | NuxtJS + Capacitor, i.e. a webview. https://raw.githubusercontent.com/advplyr/audiobookshelf-app/master/readme.md |
| ShelfPlayer | iOS | Free with IAP, $2.99 weekly / $29.99 yearly premium (offline, custom speed, sleep timer, bookmarks); repo archived, sold to Space Mushrooms; listing requires iOS 26 | https://apps.apple.com/us/app/shelfplayer/id6475221163 and https://github.com/rasmuslos/ShelfPlayer |
| SoundLeaf | iOS | Free + IAP, proprietary per AlternativeTo | https://apps.apple.com/app/soundleaf/id6738635634 |
| AudioBooth | iOS | MPL-2.0 per a mirror of its README, independent client | https://apps.apple.com/app/id6753017503 (licence file not checked at source) |
| Plappa | iOS | Free + IAP; ABS/Jellyfin/Emby; source status unknown | https://apps.apple.com/ca/app/plappa/id6475201956 |
| Vaani | Android, Linux | AGPL-3.0, Flutter; Play version paid; IzzyOnDroid, Obtainium | https://github.com/Dr-Blank/Vaani |
| ShelfDroid | Android | AGPL-3.0+, on F-Droid, Android 10+ | https://f-droid.org/packages/dev.halim.shelfdroid/ |

Where we add value: a native, non-webview, free client with the same codebase on desktop (Linux/Windows/macOS clients are thin), a non-generic UI, offline listening without a subscription, and BookBridge-correct progress sync. Android is already served by the official app plus two open-source clients, so the Android value is modest and mostly "the maintainer's own phone plus one codebase". iOS has the clearest gap (everything good is paid, freemium or archived), and that is exactly where licensing is hardest. No hype: expect a small audience.

## 7. Distribution and cost

| Path | Cost | Requirements / notes |
|---|---|---|
| Direct APK (GitHub release) | 0 | Sign with own key. Google's developer-verification programme (phased from September 2026 in four countries, wider in 2027+, with a free limited-distribution hobbyist tier) may affect sideloaded apps; scope for F-Droid-installed apps not confirmed (https://support.google.com/android-developer-console/answer/16561738, https://f-droid.org/en/2026/02/24/open-letter-opposing-developer-verification.html). Re-check before release. |
| Google Play | $25 once (https://support.google.com/googleplay/android-developer/answer/6112435) | Personal accounts created after 2023-11-13 need a closed test with 12 testers for 14 consecutive days before production (https://support.google.com/googleplay/android-developer/answer/14151465). Declare foreground-service type. Organisation account avoids the tester rule but needs a D-U-N-S number (secondary sources). |
| F-Droid main repo | 0 | FLOSS toolchain built from source; binary dependencies must come from source or Debian (https://f-droid.org/wiki/page/Inclusion_Policy). Building Qt 6.12 on their server is the problem; no Qt app recipe was found (UNVERIFIED). KDE runs its own F-Droid repos for its Qt apps (https://cdn.kde.org/android/stable-releases/fdroid/repo/). Realistic: self-hosted F-Droid repo, IzzyOnDroid (Vaani uses it), Obtainium. |
| Apple Developer Program | $99/yr (https://developer.apple.com/support/enrollment/) | Needed for TestFlight, App Store, and for >7-day installs. Free account: 7-day profiles, 3 apps per device. |
| TestFlight | included in the $99 | Still Apple distribution; the licence question in section 2 applies in the same way (inference). |
| AltStore / SideStore | 0 (+ free Apple ID, 7-day re-signing) | Third-party tools; a "profile banned" error was reported (https://developer.apple.com/forums/thread/860147). |
| EU alternative marketplace | $99 + approval | Notarisation still required; Core Technology Commission applies to digital transactions from 2026-10-01 (free-app treatment UNVERIFIED). https://developer.apple.com/support/apps-in-the-eu/ |

Money summary: Android $0-25; iOS $99/yr if store or long-lived installs; commercial Qt is the only large item and is optional.

## 8. Portability review of this codebase

Already portable (no change expected beyond build flags): `src/api/**` (Qt Core+Network, QtKeychain), `src/downloads/**` logic, `src/app/**` wiring, `PlayerController` (544 lines), `ChapterModel`/`BookmarkModel`, `CoverImage`, `Glyph`, `Theme`, `Fmt.js`, `Prefs` (QtCore Settings), the mock layer (`qml/mock/**`, usable for phone UI work on a Linux build machine with no phone), fixtures.

Needs mobile work:

| File / area | Issue | Fix |
|---|---|---|
| `src/app/main.cpp` | Style selection ends in `#else "Fusion"`, which is wrong on Android/iOS; portable-mode and dev screenshot code are desktop-only; `QGuiApplication` only | `#if` for mobile (Basic + own Theme), compile out portable mode, `Q_OS_ANDROID/IOS` keep-screen-on not needed |
| `qml/AppWindow.qml` (424 lines), `components/Sidebar.qml`, `TransportBar.qml`, `TransportInfo.qml`, `TransportExtras.qml` | Desktop shell: 1120x? window, sidebar, ~25 `Shortcut`s, `compact` mode is a resized desktop, not a phone layout | New `qml/mobile/` shell: bottom tab bar, mini-player, full-screen Now Playing sheet, back gesture. Reuse `components/` and `Theme`. |
| `qml/views/LibraryView.qml` (434), `GroupView`, `DownloadsView` | Table with sortable column headers, hover, right-click | Card list/grid, long-press `BookMenu`, pull-to-refresh |
| `qml/views/SettingsView.qml` (291) | Keyboard Shortcuts section, desktop storage wording | Mobile variant with battery/cleartext/background notes |
| `qml/views/LoginView.qml` | Desktop form | Touch form, soft-keyboard handling, cleartext warning |
| `qml/components/BookMenu.qml`, tooltips-as-accessible-names (design rule 12) | Hover/right-click | Long-press; keep `Accessible.name` for TalkBack/VoiceOver |
| `CMakeLists.txt` | `WIN32_EXECUTABLE`/`MACOSX_BUNDLE`/Linux install rules, `qt_generate_deploy_qml_app_script` only on WIN32; `qt_add_executable` already handles Android shared-lib target; `file(GLOB)` of `qml/*` would pull in mobile QML on desktop | `if(ANDROID)`/`if(IOS)` blocks; set `QT_ANDROID_PACKAGE_SOURCE_DIR`; Info.plist for iOS; icons per density; split the QML file list into `shared`, `desktop`, `mobile` |
| `src/audio/CMakeLists.txt` | `if(UNIX AND NOT APPLE AND TARGET Qt6::DBus)` is true-ish on Android (UNIX, not APPLE), only the TARGET check saves it; `APPLE AND NOT IOS` excludes iOS and links AppKit | Add explicit `AND NOT ANDROID`; add `ABP_HAVE_ANDROID_MEDIASESSION` and `ABP_HAVE_IOS_MEDIASESSION` branches in `mediasession_factory.cpp` |
| `src/audio/platform/mac/mediasession_mac.mm` | AppKit `NSImage` for artwork | Share the MediaPlayer-framework code, `#if TARGET_OS_IOS` for `UIImage` |
| `src/audio/qtaudiooutput.cpp` | Two `QMediaPlayer` instances kept alive for gapless preload: heavier on phone decoders and battery | Measure; alternative is Media3 `IAudioOutput` |
| `src/api/CMakeLists.txt` | `find_package(Qt6Keychain REQUIRED)` assumes a system package | FetchContent/submodule, built per ABI |
| `src/downloads/download_manager.cpp` (710) | No background execution; Doze/suspension | Foreground service (Android), later `URLSession` (iOS) |
| `tests/**` | `tests/audio/mediafixture.h` shells out to `ffmpeg`/`ffprobe`; `tst_mpris.cpp` needs D-Bus; `tst_macmediasession.mm` macOS only | Mobile builds set `ABP_BUILD_TESTS=OFF`; keep running tests on the desktop; add device smoke tests by hand |
| `packaging/**` | Desktop only | Add `packaging/android/` (manifest, Java service, signing script) and `packaging/ios/` (Info.plist, entitlements) |

Third-party deps: Qt (already), QtKeychain (needs cross-build), Qt's bundled FFmpeg (iOS: via `qt_add_ios_ffmpeg_libraries`), no other libraries.

## 9. Architecture changes so desktop and mobile share code

1. UI split by directory, one QML module: `qml/components/` (shared), `qml/desktop/`, `qml/mobile/`; `Main.qml` picks the shell from a C++ context property `abp.isMobile`. Avoid two copies of views by keeping view logic in small shared components.
2. `Theme.qml` gains a `dp`/scale and touch-size tokens; keep system palette rule.
3. Generalise `IPlatformMediaSession`: add `AndroidMediaSession` (JNI to a Java `MediaSessionService`) and `IosMediaSession`; add audio-focus/interruption signals (`interruptionBegan/Ended(shouldResume)`) to the interface, handled in `MediaSessionBridge`.
4. Add `IBackgroundTransfer` behind `DownloadManager` so Android/iOS can supply a foreground-service or `URLSession` implementation; default is current behaviour.
5. Build flags: `ABP_MOBILE`, `ABP_BUILD_TESTS` off on mobile, `ABP_ANDROID_MEDIA_BACKEND=qt|media3`, platform presets in `CMakePresets.json` (`android-arm64`, `ios`), no unconditional `Qt6::DBus`.
6. A `PlatformServices` object (cleartext allowed hosts, battery-optimisation intent, backup-exclusion, safe-area insets) exposed to QML, implemented per OS.

## 10. Phases, exit criteria, where verified

Estimates are focused-agent-days with ranges. Calendar time is longer (device tests, 14-day Play test).

| Phase | Work | Days | Exit criteria | Verified on |
|---|---|---|---|---|
| 0. Spike + toolchain | Install NDK 30/platform 37/Qt 6.12 Android kit on the Linux build machine; cross-build QtKeychain; app builds to APK; plays one book with screen off using QtAudioOutput | 3-5 | APK installs on the maintainer's phone, logs in to the server, audio continues 30 min screen-off, speed 1.5x keeps pitch | Build: Linux build machine (nice 19, `-j2`; ask before the first kit install if it is busy). Run: the maintainer's phone |
| 1. Shared refactor | CMake presets, platform flags, `PlatformServices`, media-session interface extension, QML split | 3-5 | Desktop builds and tests unchanged; mock phone shell renders offscreen | Linux build machine; desktop tests |
| 2. Android MVP | Phone UI shell, Java service (MediaSession, notification, focus, headset), keychain, cleartext handling, downloads in foreground service, bookmarks/sleep timer | 20-34 | Book plays for hours screen-off, phone call pauses and resumes, Bluetooth headset buttons work, progress syncs, offline book plays in aeroplane mode | Linux build machine for build/mock-UI renders; **maintainer's device** for all audio/focus/Doze behaviour |
| 3. Android release | Icons, AAB, signing, Play listing, closed test, GitHub release APK, repo for F-Droid-style install | 3-6 (+14 calendar days test) | Installable from Play closed test and direct APK; notices include Qt LGPL text and source offer | Linux build machine; maintainer's device |
| 4. iOS (gated) | Qt 6.12 iOS kit on a Mac, Xcode project, `IosMediaSession`, AVAudioSession, background mode, safe areas, darwin-vs-FFmpeg decision, build-from-source docs, object-file publication | 14-24 | Runs on the maintainer's iPhone from Xcode; lock-screen controls, call interruption, background audio work; build steps reproducible by a stranger | a Mac for builds; **maintainer's iPhone** (needs paid/free Apple ID signing, the maintainer's credentials, not agent-run) |
| 5. iOS polish | `URLSession` background downloads, backup exclusion, TestFlight/store submission if allowed | 5-9 | Downloads finish with the app suspended | a Mac; maintainer's iPhone |

Totals: Android 29-50 days (phases 0-3); iOS adds 19-33 days; whole programme about 48-83 days, of which roughly 40% is the phone UI and native media code. Biggest swing factors: Media3 vs QMediaPlayer (+/- 5 days), how much UI is shared with desktop, and whether iOS background downloads are in v1. Everything depends on desktop being finished first, because a moving `PlayerController` contract wastes mobile work.

## 11. Risk register

| # | Risk | Likelihood | Impact | Mitigation |
|---|---|---|---|---|
| R1 | App Store rejects or later removes an LGPL-Qt, statically linked app, or the licence position is wrong | Medium (unknown) | High: iOS unusable | Ask Qt in writing; ship object files and build docs; maintainer decision 1; fallback G or sideload only |
| R2 | QMediaPlayer/FFmpeg on Android misbehaves in background (stall on screen lock, no focus handling, pitch artefacts, battery) | Medium | High | Day-1 spike; Media3 `IAudioOutput` as fallback |
| R3 | Qt 6.12 iOS minimum is iOS 18 and Qt's iOS FFmpeg/AVAudioSession sharing causes audio-session conflicts | Medium | Medium | Test on device early; darwin backend as alternative |
| R4 | QtKeychain cross-build or locked-device keychain failure causes silent logouts | Medium | Medium | Spike keychain in Phase 0; set accessibility to after-first-unlock |
| R5 | Cleartext HTTP servers cannot connect on phones | High | Medium | Network-security config, ATS exception for local networks, clear login error |
| R6 | Google developer-verification / Play 12-tester rule delays release | Medium | Low-Medium | Direct APK first; organisation account if needed |
| R7 | Desktop contract keeps changing under the mobile branch | Medium | Medium | Start mobile only after desktop freeze; keep mock layer as test seam |
| R8 | Scope: phone UX done by agents cannot be judged without a device; "generic" look returns via Material defaults | Medium | Medium | Basic style + own Theme, screenshots of real device by the maintainer at each milestone |

## 12. Open decisions for the maintainer

1. iOS licensing stance: A (Android only for now), B/C (source/sideload only), D (try the App Store with open-source Qt, accept the risk), E (buy commercial Qt), F (GPL relicense), or G (native Swift later). Recommend A+B now, D only after the Qt Company answers.
2. Android engine: keep Qt Multimedia (cheaper, desktop parity) or build a Media3 `IAudioOutput` (more robust, Android-only code)? Recommend decide after the Phase 0 spike.
3. Distribution target for Android: direct APK + self-hosted/IzzyOnDroid first, then Play (needs $25 and 12 testers for 14 days). Is Play worth the friction for a free app?
4. Scope of v1 on phones: streaming + progress sync + offline downloads + sleep timer, or also bookmarks, series/authors views, podcasts (podcasts are not in SPEC.md)? Recommend the first, no podcasts.
5. Budget and hardware: Is $99/yr Apple membership acceptable, will the maintainer test on an iPhone (do they have one? not stated), and may agents install the Android NDK/Qt kits on the Linux build machine (disk, load) and run the first build while it is idle?

## 13. Not verified

- Qt 6.12 exact NDK/SDK pins beyond one fetched page (search snippets disagreed); aqt support for 6.12; whether Qt 6.12 iOS builds are static-only and whether Qt's iOS FFmpeg is LGPL-clean.
- Any current Apple/Qt statement on LGPL Qt in the App Store; Apple's current review behaviour for such apps.
- Qt FAQ 2.15 text (404 at source), TestFlight licence treatment, free-app treatment in the EU marketplace terms.
- Audio-focus behaviour of QMediaPlayer on Android, HLS in Qt's FFmpeg on mobile, QTBUG-134659 contents, vvave Java file contents.
- F-Droid main-repo acceptance of a Qt app; Google developer verification impact on F-Droid-installed apps.
- Cleartext/ATS, backup-exclusion and iOS interruption behaviour were taken from general platform knowledge, not from fetched pages.
