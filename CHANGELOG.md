# Changelog

All notable changes are listed here. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and the project follows [Semantic Versioning](https://semver.org/) (policy and release steps: [docs/releasing.md](docs/releasing.md)).

Release tooling (`scripts/release-notes.sh`) looks for a section named after the version, for example `## [0.2.0]`. When cutting a release, move the entries of `[Unreleased]` into a new section for the version and date it.

## [Unreleased]

## [0.3.3-rc.1] - 2027-01-02

First release candidate of 0.3.3: the Finished button is gone from Now Playing, and casting now writes what it is doing to the log so a speaker that connects but stays silent can be diagnosed. It is a test build (turn on Settings > Updates > Include release candidates to get release candidates in the app). Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Changed

- The Finished button is gone from Now Playing so it cannot be hit by accident; mark a book finished with a long press on its tile.
- Casting writes what it is doing to the log (Settings > Share log) so a problem with a speaker can be diagnosed; no tokens or session ids are logged.

## [0.3.2] - 2027-01-02

Release 0.3.2: Chromecast casting from the Android app, an audiobook equalizer on Android, joining a gateway by invite, ebook sync set up by the gateway, and an optional switch for release candidates in the update check. Casting has been tested against a test receiver and through the gateway, and less on real speakers and TVs, so please report anything odd. The Windows files are experimental. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4.

### Changed

- The Android release file is now named `oriel-X.Y.Z-android-arm64.apk` (no `-upload-key`), and the Play-only `.aab` is no longer attached to the GitHub release. The in-app updater accepts both name shapes, but versions already installed (0.3.1 and older) only know the old shape, so they need one manual install of this file before in-app updates work again.

### Added

- Chromecast casting on Android: a Cast button in Now Playing opens a device picker (devices found on the network, or add one by IP address). Playback moves to the device at the same position and the phone stays the remote: chapters, sleep timer, bookmarks, progress sync, lock screen, notification and Android Auto keep working. The device plays the book from your server through its token-free session address, so your account token never leaves the phone. Speed is limited to 2x while casting. It also works through an Oriel gateway, including for a speaker on another network (the gateway needs its cast update).
- Audiobook EQ on Android: six presets (Off, Car, Voice clarity, Muffled recording, Warm narrator, Fast listening) under Settings > Playback > Sound or from the Sound tile on Now Playing. It applies to the phone, the notification and Android Auto alike.
- Join by invite: the owner of a gateway can send you a link or a short code. Paste it on the first sign-in screen; Oriel asks you to choose a password, waits while the owner approves you once, then creates your account and signs you in. Ebook sync is set up in the same step.
- Ebook sync set up by the gateway: when the gateway owner sets a profile, a phone that pairs with it gets the ebook sync (BookBridge) address filled in by itself, with one address for the gateway and one for the home network. A device the owner links to your account sets up its own ebook sync login the first time it connects, with nothing to type. A login you typed yourself is never replaced.
- Settings, Updates has a new switch, "Include release candidates" (off by default). When on, the update check also offers test builds, which may be less stable; it is still a single request to GitHub.
- TestFlight builds from release tags, once the owner enables them.

### Fixed

- Casting: a slow reconnect to a cast device is no longer aborted and restarted by the retry timer.
- Joining by invite no longer waits up to ten seconds for the first full session after the account is created.
- Android Auto: the Downloads list shows downloaded books even when the library catalog is empty or does not know them.
- The realtime connection now logs why it drops, so a link that keeps reconnecting shows in Settings > Share log whether the network path or the app stalled.
- The iOS build compiles again, and the Windows and macOS release jobs no longer fail on pre-release tags.

## [0.3.2-rc.8] - 2027-01-02

Eighth release candidate: the unpublished rc.7 (linked phones set up their own ebook sync login, faster first sign-in after joining by invite) plus a switch for getting release candidates through the app's update check. Install this one by hand once; later release candidates can then arrive as updates for anyone who turns the switch on. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.4 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- Settings, Updates has a new switch, "Include release candidates" (off by default). When on, the update check also offers test builds (release candidates), which may be less stable; it is still a single request to GitHub.

## [0.3.2-rc.7] - 2027-01-01

Seventh release candidate: a phone the owner has linked to your account on the gateway now sets up its own ebook sync login. Joining by invite no longer waits up to ten seconds for the first full session after the account is created. Casting to a speaker or TV through the gateway needs a gateway update (it works with this build once the gateway has it). Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.4 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- A device you already paired, once the owner links it to your account on the gateway, now sets up its own ebook sync login the first time it connects. You do not type anything and see nothing. If it cannot (the account is not finished, the server is away), the note in Settings stays and the app tries once more at the next refresh. A login you typed yourself is never replaced.

## [0.3.2-rc.6] - 2027-01-01

Sixth release candidate: the first with joining a gateway by invite and with ebook sync set up by the gateway. It also carries the Chromecast reconnect fix from the unpublished rc.5. Invite links do not open the app directly yet (they open a small page with an "Open in Oriel" button); typing the invite code on the first sign-in screen always works. Verified only against test servers and a live gateway without a phone, so treat it as a test build. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.4 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- Ebook sync set up by the gateway: when the gateway owner sets a profile, a phone that pairs with it gets the ebook sync (BookBridge) address and user name filled in by itself. At sign-in Oriel tries your Audiobookshelf login against that address and keeps it if it works, so ebook sync is on without typing anything again. The profile can hold two addresses, one for the gateway and one for the home network, and Oriel uses the one that matches how it is reaching Audiobookshelf right now. If the server wants a different password, a note after sign-in points to Settings, where the address and user are already filled in. The profile never carries a password and a server you saved yourself is never replaced.

- Join by invite: the owner of a gateway can send you a link (or a short code). Open it, or paste it on the first sign-in screen, and Oriel fills in the server address, asks you to choose a password, waits while the owner approves you once, and then creates your account and signs you in by itself. There is no pairing code to read out and no second password to type. Ebook sync is set up in the same step: the server hands Oriel its own login, which is kept in the system keychain and never in a settings file. Settings, Ebook sync then says "Set up by your server" with a Refetch button (for a changed login) and a way to use your own settings instead. Links also work as `oriel://invite?...`. Your password is kept in memory only: if you close the app before the account is made, Oriel asks for it again. Direct sign-in and the pairing-code flow are unchanged. Opening a link straight into the app from a web page needs the owner's setup (see docs/remote-access.md); pasting always works. Scanning a QR code is not in this release.
- A phone now also applies the gateway's ebook sync address and user itself, as the desktop app already did.

### Fixed

- Casting: a slow reconnect to a cast device is no longer aborted and restarted by the retry timer, so one dropped connection no longer produces several connection attempts to the device (from the unpublished rc.5).

## [0.3.2-rc.5] - 2026-12-31

Fifth release candidate: rc.4 plus the Chromecast reconnect fix. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.4 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Fixed

- Casting: a slow reconnect to a cast device is no longer aborted and restarted by the retry timer, so one dropped connection no longer produces several connection attempts to the device.

## [0.3.2-rc.4] - 2026-12-31

Fourth release candidate: the first with Chromecast casting from the Android app (found devices, add by IP, speed capped at 2x while casting). It has only been tested against a fake receiver so far, so treat it as a test build. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.3 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- Chromecast casting on Android: a Cast button in Now Playing opens a device picker (devices found on the network, or add one by IP address). Playback moves to the device at the same position and the phone stays the remote: chapters, sleep timer, bookmarks, progress sync, lock screen, notification and Android Auto keep working. The device plays the book from your server through its token-free session address, so your account token never leaves the phone. Speed is limited to 2x while casting. No Google Play services needed. Shared Cast sender in the core, so desktop casting can follow. Verified against a fake receiver only, not yet on a real device.

### Fixed

- The Windows release zip job no longer fails at its first step: the build script passed the release flag to CMake one character at a time (a PowerShell splatting slip), so the configure step always rejected it.

## [0.3.2-rc.3] - 2026-12-30

Third release candidate: the first one that carries the audiobook EQ (Android), the Android Auto downloads fix, the new Android file name and the realtime-connection diagnostics. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.3.2-rc.2 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Changed

- The Android release file is now named `oriel-X.Y.Z-android-arm64.apk` (no `-upload-key`), and the Play-only `.aab` is no longer attached to the GitHub release. The in-app updater accepts both name shapes, but versions already installed only know the old shape, so they need one manual install of the new file before in-app updates work again.

### Added

- Audiobook EQ on Android: six presets (Off, Car, Voice clarity, Muffled recording, Warm narrator, Fast listening) chosen under Settings > Playback > Sound or from the Sound tile on Now Playing. It applies to the phone, the notification and Android Auto alike, changes live without a click, and each preset lowers the level enough that a full-scale tone cannot clip. The presets are untuned starting points and have not been heard on a device yet; iOS follows. See [docs/eq.md](docs/eq.md).

### Fixed

- The realtime connection now logs why it drops (handshake ping interval and timeout, frame and ping counts, age of the last frame, worst event-loop stall, close code and reason) so a link that keeps reconnecting every minute shows in Settings > Share log whether the network path or the app stalled. The cause of that reconnect loop through the gateway is still being tracked down.
- Android Auto: the Downloads list shows downloaded books even when the library catalog is empty or does not know them (an offline start, or a sync that failed), so the car no longer says "No items" while a downloaded book plays. The browse file is also rewritten in that state.

## [0.3.2-rc.2] - 2026-12-28

Second release candidate: the first one failed in the macOS dmg check and the TestFlight upload (both fixed below). Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.2.0 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Fixed

- A pre-release tag such as `v0.3.2-rc.1` no longer fails the macOS dmg check: the bundle version is the numeric `X.Y.Z`, so the check now compares against that.
- The iOS device Qt kit download now includes its add-on modules (WebSockets, Multimedia and others); they were not found, so the TestFlight build stopped at configure.

## [0.3.2-rc.1] - 2026-12-28

Release candidate, mainly to try the TestFlight upload. Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.2.0 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- TestFlight builds from release tags, once the owner enables them.

### Changed

- CI now builds the iOS Simulator app on every change to native code, so iOS breakage shows up in a pull request.

### Fixed

- The iOS build compiled no more: the updater's restart hook used `QProcess`, which does not exist on iOS.

## [0.3.1] - 2026-12-27

Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.2.0 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Changed

- The macOS dmg now opens as a designed installer window (blue gradient, "Drag Oriel to Applications" with an arrow, the app and the Applications link side by side, licence files kept out of view), built with `dmgbuild` instead of a plain `hdiutil` image. The labels stay readable in both light and dark Finder appearance. The app inside is now named `Oriel.app`.
- The macOS release dmg is signed with a Developer ID, notarized and stapled by the release workflow when the maintainer's Apple secrets are set, and then named `oriel-X.Y.Z-macos-arm64.dmg` (no `-unsigned`). Without the secrets it is still ad-hoc signed and named `-unsigned`. A stable signature also stops the repeated keychain prompts after an update. The in-app updater finds both names.
- Desktop: everything Oriel keeps in the OS keychain (sign-in and refresh tokens for each server and account, the Cloudflare Access token, the BookBridge login and the gateway device key) now lives in one keychain item, `oriel` / `vault`, read once per launch. Before, each secret was its own item, and on macOS an updated build (a new code identity) asked for the keychain password once per item, around seven times. Existing items are moved over automatically the first time each is read, and an old item is deleted only after the new one is safely stored, so logins and gateway pairing survive; if the keychain refuses the write, the old items stay and the move is retried next launch. After an update from an older version macOS may still ask once per old item during that move, then no longer. Android and iOS are unchanged. See `docs/secrets-handling.md`.
- The phone sign-in is now three short steps with a step indicator ("1 of 3") and Back: the server address, then "Connected to <host>" or, behind an Oriel gateway, the pairing code with Copy and Share buttons, what to tell the owner and a clear state for waiting, approved, denied, timed out and offline, then the username and password. The old single form is gone; the plain-http note is now an amber caution and never blocks Continue. The desktop sign-in is unchanged. After the owner approves a gateway pairing the phone moves on to step 3 by itself after about 1.5 seconds (the Approved message stays up meanwhile, and Continue remains as a fallback), and step 3 now shows "Connected to <host>" on the direct and the gateway path.

### Added

- Oriel checks the address before sign-in: it asks the server what it is, so an unreachable address, something that is not Audiobookshelf, a Cloudflare Access refusal and an Oriel gateway each get their own readable message. A gateway is only treated as one when it says so itself (the `X-Oriel-Gateway-Error` header) or answers its own unauthenticated pairing endpoint.
- Android: the pairing code can be shared to another app, and TalkBack reads sign-in state changes aloud.

### Fixed

- Closing the reader while a book was still being prepared could crash; closing now waits briefly for the running build.

## [0.2.2] - 2026-12-27

Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.2.0 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- An update check, fed by the GitHub Releases of this project: Settings > Updates (desktop and phone) has a switch "Check for updates on start" (on by default), a "Check now" button that shows the result in place (latest, newer with the release notes, or a readable error when offline or rate limited), and an "Update" button that appears only when a newer version exists. Update downloads the file for your platform, checks it against the release's `SHA256SUMS.txt` (a mismatch deletes the file and installs nothing), and then: Android hands the APK to the system installer (it asks once to allow installing from Oriel, and Android only accepts an update signed with the same key); a Linux AppImage replaces itself atomically and offers a restart; macOS downloads the dmg to Downloads and opens it; Windows and non-AppImage Linux open the release page; iOS has no Update button. Nothing is ever installed without pressing Update. A small notice appears on start when a newer version is found. api.github.com and the release download hosts are the only built-in addresses, used only for this, nothing is sent but the request, at most one check per launch and every six hours, and copies installed from Google Play never check or update themselves. See `docs/updates.md`.

### Changed

- Android: the app is now compiled against Android 37 (`androidx.core` 1.20.0 needs it). The minimum Android version (9) and the target version stay the same.
- The GitHub Actions used to build releases are updated (checkout, artifact upload and download, Java setup and others).

## [0.2.1] - 2026-12-27

Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: unchanged from 0.2.0 (Linux AppImage and Android Qt 6.12.1, Windows Qt 6.10.3, macOS Qt 6.12.1 from Qt's official binaries, minimum macOS 14.4).

### Added

- A server marker on the progress bar, on the desktop and the phone: when Audiobookshelf holds a different position for the open book (you listened on another device, or the server is simply ahead), a small amber flag shows where, with the device name when the server says it. Click or tap it to jump there; "Jumped from ..., Undo" brings you back. Settings > Playback has a switch, "Show where the server is on the progress bar" (on by default), on the desktop and the phone; off hides the flag completely (not drawn, not focusable, not announced). It appears from 30 s apart and hides again under 15 s, and never when this device's own unsynced position is the newer one.
- A sync button in the desktop toolbar (the round arrow, same as Ctrl+R / F5): refreshes the library, pulls your progress and sends what is waiting, spinning while it runs; a paused book jumps to the newest position.

### Fixed

- Android Auto showed "Opened on Phone" instead of Oriel's car screen when Android Auto was installed from Google Play with a signing key that was not on Oriel's short list. A package on the allow-list is now also trusted when Google Play installed it, and a refusal now writes the installer and certificate hashes to the log (Settings > Share log).
- Android: opening an ebook after the sign-in had expired failed with "Cannot download the book" until Retry. The reader now waits briefly for the session to renew and asks again. A 404 from the server now says the server has no ebook file for the title instead of repeating its bare reply.

## [0.2.0] - 2026-12-25

The first versioned state of the project (it was 0.1.0 in the tree, never released). Linux and macOS (Apple Silicon) build and pass the test suite; Windows builds and packages in CI but has not been run by hand; the Android app runs on a phone and in Android Auto. CI builds are unsigned or test-signed.

Qt versions, for the source offer in `THIRD-PARTY-NOTICES.md`: Linux AppImage and Android use Qt 6.12.1, the Windows installer and zip use Qt 6.10.3, and the macOS dmg uses Qt 6.12.1 from Qt's official macOS binaries (minimum macOS 14.4).

### Review fixes after the first 0.2.0 build

Fixes from the review rounds of 2026-12-24 and 2026-12-25, by area.

**Interface leftovers**

- UX round 3 leftovers (R3U-1, 9, 11, 14, 18e): the library views search and filter in C++ (`LibraryViewModel`, one per screen) instead of JavaScript, so searching a large library is no longer bound by JavaScript; Authors and Series lists no longer re-walk the library when the search changes; books that are not downloaded are dimmed and say "Needs the server" while the library is the saved copy; "Sign in" on the restore splash cancels the restore in the session; the play buttons spin while a book loads or a Play is being worked out; the Menu key opens the book menu at the focused item. `mockups/tests/run.sh` now fails on "Unable to assign", "Binding loop" and "ReferenceError" from our QML.

**Accounts and storage**

- One account per store. The audio and ebook position queues, finished marks, cross-format history, `catalog.json` and `browse.json` belong to one `user@server`. When another account (or none) becomes current, through sign-out, a new login or a different restored session, the files are set aside under `accounts/<tag>/`, the in-memory copies and the cover cache are cleared before anything can be uploaded, and signing back in as the same account brings them back. Files from older builds are adopted by the first account that signs in.
- Single instance on the desktop: starting Oriel a second time raises the running window and exits (`ORIEL_MULTI_INSTANCE=1` turns this off). The writer lock no longer goes stale by age, so a second writer cannot take it over from a running one.
- Sign-out warns about unsent changes. The desktop dialog and the phone sheet say how many changes are still waiting (positions, finished marks, ebook positions) and offer to sync first.

**Sign-in and startup**

- A splash is shown on the desktop until the saved session is restored or rejected, instead of flashing the sign-in form.
- Addresses typed without a scheme are accepted (https is assumed) and the normalised address is shown back. Both sign-in forms share one plain-http warning, so the desktop now warns too.
- Desktop Library shows loading, error (with Try again) and empty states.
- Gateway cue on sign-in, and the gateway banner is no longer hidden by gateway errors. Sign-in errors tell DNS failure, refused connection and no network apart, and name an address that is not an Audiobookshelf server. When the gateway is not paired yet, a blocked request says so.
- Android asks for the notification permission once, with an explanation, at the first Play or download, not at launch.

**Network and tokens**

- A failed token refresh (network, 5xx, 429) is no longer treated as a sign-out; stored credentials are removed only when the server refuses the refresh (401/403). On restore, a 401/403 deletes the stored token only when the answer comes from Audiobookshelf; an answer from a proxy or WAF signs out in memory only.
- The access token is only sent to the exact server, BookBridge and gateway hosts (no "last two labels" match). The stream relay refuses redirects it should not follow and answers 502.
- A random device id per install, kept in settings, and the real app version and host name in the device info sent to the server.
- Gateway and pairing clients retry a replayed or bad nonce at most twice in a row before the normal backoff. A `cf-access-*` header is treated as a Cloudflare Access refusal only on a 401/403 or a redirect, so a WAF or gateway page is not mistaken for it.

**Android**

- The token vault keeps its entries on transient errors; they are deleted only for a bad GCM tag, an invalidated or lost key, or a bad format.
- App backup and device-to-device transfer are off (`allowBackup=false` and extraction rules). The cleartext-http decision is documented.

**Phone and desktop UI**

- Home shelf tiles get the long-press menu that Library tiles already had; on the desktop a touch long-press on a tile opens the context menu, and tiles have an accessible "more actions" element.
- The "Finished" notice on Now Playing no longer covers the Finished tile, so a second tap no longer lands on the notice's Undo and flips the mark back.
- The pairing link in the gateway panel has a Copy button. The pairing QR code is removed.

**Sessions, accounts and downloads (round 2)**

- Sign-in survives a restart on Android 9 to 12: a call that only exists on Android 13 made the token vault fail there, so no sign-in lasted.
- Sign-in survives a restart behind a gateway (the refresh token travels in a cookie), and a rotated access token reaches the audio stream, downloads and the Android notification. When the server refuses the refresh, the app says "Your session expired. Sign in again." and signs out in memory.
- First sign-in at a gateway that is not paired starts the pairing by itself and signs in once it is approved.
- A key-store error (a locked or broken keychain) no longer drops the pairing, and a 404 from the gateway is not taken for a revoked device. The sign-in screen offers Try again.
- Downloads, last-played times, annotations and offline positions belong to one account, like the other stores, and are put back when that account signs in again. Removing a download asks for confirmation.
- A failed first library fetch is retried instead of leaving the library empty until the next restart.
- Phone and desktop show a restoring splash instead of the sign-in form, and the phone offers Continue offline after 5 seconds.
- When a book ends and the next one in its series is known, Now Playing offers "Up next in <series>: <title>" with Play and Dismiss.
- The sleep timer keeps its deadline across pauses and sleep, counts the time you actually listened, and re-anchors on a chapter end. Adopted server positions carry the server's last-update time, so "last played" order is right after a restore.
- The EPUB reader finishes a book only when you page to the end, stays open when the player changes book, caps the depth and entry count of files it reads, and parses a book off the interface thread so a large EPUB no longer freezes the window. BookBridge addresses default to https and its answers are size-capped.
- On Android, log lines and shared logs have addresses and tokens removed, the notification permission is asked at first use, and several calls that need a newer Android than 9 are guarded.

**Held changes and text safety (round 2)**

- Settings shows how many changes are held for other accounts on this device ("3 changes are waiting for alice@server"), on the phone and the desktop and in the remote replica. A human label is stored next to each held queue; queues held by older builds say "another account".
- Tooltips (icon buttons with a book title), the sign-out dialog title, sheet and top-bar titles, the series confirmation and sheet messages are rendered as plain text, so a title that looks like markup is shown literally.

**Build, tests and release (round 3)**

- The release guard refuses a tag while `[Unreleased]` still holds entries, so notes cannot be left out of a release.
- Third-party notices and the privacy policy now describe the gateway and BookBridge, the Qt version per package is stated in the release notes, and the unused QR code library is gone.
- Fixed a use-after-free in a test fixture that made the downloads test fail now and then.
- Minimum Qt and CMake versions in the documentation now match what the code builds with.

**Speed**

- Pulling the library no longer scans the whole book list once per progress row, and the cross-format history file is written once per pull. The library listing is requested with `minified=1`.

**Build, CI and docs**

- Release workflow: actions are pinned by commit SHA, Gradle dependencies are tracked by Dependabot, the draft release waits for a green `ci` run (`ci.yml` and `android.yml`) on the tagged commit, and so do the Linux, macOS and Android build jobs, so the signing key is not decoded for a commit that failed CI. A failed Windows job is shown in the release summary.
- Tests wait on conditions instead of fixed sleeps in the page and performance tests; perf budgets scale on CI. What still waits and what is skipped: `docs/testing.md`.
- The Android harness projects moved to `tools/android-harness`; unused `withSessionQuery` and `fetch(bool)` were removed.
- Licence texts for the Android dependencies, Apache-2.0 and micro-ecc; README, known gaps and SECURITY refreshed.

### Added after the first 0.2.0 build

- Mark as finished / Mark as not finished (the web app's "mark as read"), for audiobooks and ebooks, on the desktop and the phone: the book's context menu (right click, a "..." on hover or focus on tiles and rows, long press and the overflow on the phone), the book page, Now Playing (a Finished tile on the phone, a button on the desktop), the reader's menu, and "Mark series as finished / not finished" on the series banner (asks first and names the book count). Every mark shows a notice with Undo; finished titles carry a check badge on their tile; the phone library has a "Not finished" chip next to "Finished". The change shows at once and is queued on disk (`finished-marks.json`), so a mark made offline goes to the server when the network is back. A queued or just-sent mark wins over older server rows (a socket echo, a catch-up pull or a library refresh cannot flip it back), and the position queue no longer uploads an older position over it. "Not finished" keeps the position (an Undo restores exactly what the mark replaced; a book that ended starts again from 0). Merged audiobook + ebook titles mark both items. See docs/sync.md, "Marking a book finished".
- Series page header: opening a series now shows a banner above the books (cover fan, series name, authors, book count, total listening time, ebooks, "3 of 8 finished" with a progress bar, a Start series / Continue button and a volume-order switch). It scrolls with the grid or list, on the desktop and the phone (`qml/components/SeriesHeader.qml`). Unnumbered volumes now sort after the numbered ones.
- An audiobook and an ebook of the same series volume (same author, series and number) now show as one title even when their titles differ (`mergeEditions`, third matching pass).
### Added (Android release readiness)

- Android release readiness (milestone A7): an adaptive launcher icon with a monochrome layer for Android 13 themed icons, a headphones status-bar and car attribution icon, release signing from `~/.oriel/keystore.properties` or `ORIEL_KEYSTORE_*` (nothing secret in the tree), `scripts/build-android-release.sh` for the release APK and the AAB, R8 rules for the Media3 service (opt-in), and the Play listing, privacy policy, Data safety, content rating, Android for Cars and closed-test material in `docs/play/`.

### Fixed (phone and Android)
- The progress bar no longer jumps when you click or tap beside the handle (an easy accident that lost your place): only dragging the handle seeks. Settings > "Click the progress bar to seek" turns the old behaviour back on.
- Any seek of more than 90 seconds shows "Jumped from 1:02:10" with Undo for about 9 seconds (desktop and phone).
- Continue Listening and the sidebar count now update the moment a book is marked finished (they used to refresh only after switching views).

- Mark as finished: a mark whose first send failed while the network came back at the same moment could sit queued until the next 60 s tick. The trigger (network regained, sign-in, Sync now) arrived while the failing PATCH was unanswered, was skipped as "already in flight", and nothing re-ran it when the failure came in. A skipped trigger is now remembered and the send is repeated once the in-flight attempt fails (`OrielCore::m_finResend`).
- Reader: an ebook opened at its one-page cover ('Page 1 of 1') even with a start-reading mark. An earlier open that never paged had saved the cover as the reading position, and a saved place beat the mark. A saved place still in the front matter before the start mark and unread (the first document at its top, or under 0.5% of the book) now counts as not started and opens at the start mark; and an opening that was never paged or scrolled no longer saves or syncs a position. The footer says 'Front matter' on those pages, and a 'Start of story' action (the Contents sheet on the phone, the More menu on the desktop) jumps to the mark.
- Phone login: after Sign Out (and on a relaunch) the page could paint blank while the keyboard strip showed no keys: an input method reporting itself visible with an empty or full-screen rectangle squeezed the form to nothing. The keyboard overlap is now ignored for an empty rectangle and never takes more than 55% of the page.
- Phone: the keyboard stayed up over Home after signing in or after a relaunch with a saved session. The login page raised it for the moment it was on screen while the session was restored, and Android ignored the hide that followed. The first field now takes the focus 0.9 s after the page appears, once the core has answered about the saved session (`session.ready`) and only if the page is still showing, and the page drops its focus and hides the keyboard when it goes away or Sign In is pressed.
- Phone login fields: user name and address fields are marked sensitive and lower-case as well, so the input method does not compose (preedit) text in them; the password field already was.
- Phone series list: an ebook-only series showed "0 m" as its time; it shows the number of ebooks instead (desktop list too).
- Settings: "Not synced since the app started." showed until the first manual sync although the core pulls your progress at start and on reconnect; any completed pull now counts as the last sync time.
- Phone reader: a page turned in the last 2.5 s before the app left the foreground was not saved (the reading position is saved after a pause), so the book came back a few pages early or at the cover. The position is saved as soon as the app is no longer active.
- Phone Downloads: a downloaded book's own cover (a local file) was drawn as a blank box in the list row; local covers are now decoded at the size they are shown.
- Android: Listen on a book that was not loaded sent `play` to the player before its source (`CoreServer::playWhenLoaded` played from inside `hasBookChanged`, ahead of `setSource`). The bridge answered "nothing to play" and paused the core, then the book started anyway: audio running, the UI paused with an error, and no progress synced. The play now follows the load.
- Android: a tile tap (Home, Continue) started the book instead of only opening the full player: a plain `loadBook` from a UI means "listen" to the core. Tiles and the paused Continue path now use the parked load.
- Phone Now Playing on its side (about 900 x 360 dp): the transport and the action row were below the screen. Cover and title sit left, the controls right; chapters open as a sheet.
- Phone Home: an empty "Continue" shelf (a blank strip with a second heading) showed above the "Nothing in progress" block.
- Phone series page: the banner's top (title, cover fan) sat above the viewport once its summary had filled in.
- Android: "Pause when headphones are unplugged" now does what the setting says. The player used to pause on unplug whatever the setting was; the core now switches Media3's noisy-audio handling with it (wired, Bluetooth and USB audio).
### Added (phone sync)

- **Sync now on the phone.** Pull down on Home or Library, the Sync now button on Home, and a Sync now row in Settings run one pass in the core: library, your progress and anything still waiting to be sent. The notice shows the result, with Retry after an error.

### Changed (phone sync)

- **Play continues from where you stopped reading.** Pressing Play on a book that is already open (transport bar, mini player, Now Playing, reader controls) now starts from the ebook position when you read more recently than you listened, with an Undo notice. The notification, headset, Bluetooth and Android Auto Play buttons do the same silently when the app can convert the position, and write it to the log.

Highlights:

- **Mobile app (Android).** Phone and tablet UI (library, Now Playing, downloads, settings, reader), a headless core in its own process with a Media3 playback service, and offline downloads that survive the app being swiped away.
- **Android Auto.** Browse, search and resume from the car, five action buttons in the car and the media notification.
- **Live sync.** A realtime socket keeps listening positions in step between devices without polling; positions that could not be uploaded are queued and delivered later.
- **Cloudflare Access.** Remote servers behind Cloudflare Access sign in with a service token kept in the secure store.
- **Listening and reading as one position.** A title with an audiobook and an ebook starts from wherever you stopped in the other format.
- **Reader modes and keyboard.** Page, two-page and scroll layouts, page-turn animation and full keyboard control on the desktop.
- **Persistent logging.** An Android diagnostics log (7 days) that Settings, About can share, with the app version in its first line.
- **Versioning.** The version shown in Settings, About ("Oriel 0.2.0", build id on a second line, tap to copy), in the log header and in the Android `versionName` / `versionCode`, all from one number in `CMakeLists.txt`.

### Added (since 0.1.0)

- Semantic versioning (`docs/releasing.md`): `project(oriel VERSION ...)` in `CMakeLists.txt` is the single source; the app shows it in Settings, About (build id and git hash on dev builds, plain version on release builds), in the log header and in the Android `versionName`; `versionCode` is `major*10000 + minor*100 + patch`; pre-release versions such as `0.3.0-beta.1` work end to end (`-DORIEL_PRERELEASE=beta.1` or `-DABP_VERSION=...`). The Windows executable carries a version resource.
- Desktop reader: layout modes and full keyboard control (`docs/reader-modes.md`). The display options (Aa) now offer Page (as before), Two pages (side by side, one page again when the window is narrow) and Scroll (the chapter as one scrolling column with a scroll bar; saved location, bookmarks, search, selection, highlights and audio follow all work in it), and a page-turn animation (None, Slide, Fade). Keys: Space and Shift+Space, Up and Down, Home and End (chapter), Ctrl+Home and Ctrl+End (book), Ctrl+Left and Ctrl+Right or `[` and `]` (chapters), and `?` or F1 for the list; the keys stay quiet while a text field has focus or a popup is open. In Read Along, Space keeps play and pause.
- Listening and reading as one position (`docs/sync.md`, "Listening and reading"). A title with an audiobook and an ebook now starts from wherever you stopped in the **other** format, whichever you used most recently (server clock, skew-corrected, and only a real change of position counts as a move, so an unrelated `lastUpdate` bump does not win; moves within 30 s of each other, a finished winner, a missing word map and a gap in the map each keep both positions as they are). **Listen** (book page, Resume, a Home tile, Read Along, desktop open) parks the audio at the text position where you stopped reading, paused, with "Resumed from where you stopped reading (Chapter N)" and Undo; **Read** (book page, the Now Playing Read tile, the library menu) opens at the text position of the audio, with "Opened where you stopped listening" and Undo. Nothing is written to the server until you play or read from the adopted place, a playing book and a reader you have used are never moved, and Undo is remembered so the same position is not offered twice. New setting "Continue between listening and reading" (on by default) on the phone and the desktop. Core: `CrossFormatStore`/`CrossFormatPosition` (`src/api/cross_format.*`), `CrossFormatService` (mirrored over the core IPC as `cross`), `PlayerController::adoptPosition/undoAdoption/loadBookParked`; reader: `PositionConverter` (own BookBridge session, tolerance 20 s / 2000 characters), `ReaderController::adoptLocation/restoreOwnLocation`; QML: `Continuity`.
- Remote access behind Cloudflare Access (`docs/remote-access.md`). A first-class "Remote access (Cloudflare Access)" credential (Client ID and Secret, or a pasted `id:secret` / `oriel-access://<base64>`) on the sign-in screen (collapsed) and in Settings, desktop and phone, with a one-tap clipboard import on the phone. It is kept in the secure store (Keychain, Credential Manager, libsecret, Android Keystore), never in settings or logs, and Oriel sends `CF-Access-Client-Id` and `CF-Access-Client-Secret` on every request to the server's host: HTTP, token refresh, the login request, downloads, covers in the UI, BookBridge, the realtime socket handshake, ExoPlayer streaming (Android) and a loopback relay for desktop audio. One choke point (`RequestGate`, `GatedNam`) and a test that fails when a request is built around it. A refusal by the gateway (`cf-access-*` header, a redirect to `cloudflareaccess.com`, an edge 401/403) shows "Remote access token rejected or missing" with a button to Settings, is treated as offline for sync with a back-off, and never signs you out of Audiobookshelf or follows the login redirect.
- Positions follow you between devices without polling (`docs/sync.md`). A minimal socket.io v4 client over QtWebSockets (`RealtimeClient`) keeps a realtime channel to Audiobookshelf in the desktop app and in the Android `:core` process: another device's pause or sync reaches this one in about 10 ms on a LAN and goes through the existing baseline rule (adopt silently when this device has no unsynced move, conflict rules otherwise). A parked, paused book moves to the new position with a "Position updated from <device>" notice; a playing book is never seeked. Reading positions follow too (an open reader jumps; Read Along follows the audio). Catch-up pulls (one `GET /api/me`) run when the network is regained, when the app comes to the foreground, when Android Auto connects, and when the socket reconnects; queued positions upload the moment the network is back. The Android socket closes after 10 minutes of background idleness with nothing playing. Every decision is in the persistent log (source, book id, local and server position, outcome).
- A generic list of extra request headers (`network/extraHeaders`, empty by default) applied to HTTP, downloads and the websocket handshake. No UI; the Cloudflare Access section above is the supported way.
- Conflict notices (a position kept or replaced when two devices moved the same book, more than 60 s apart) are now shown (a snackbar on the phone, a small bar on the desktop).
- Persistent diagnostics log (Android): `filesDir/logs/oriel-YYYYMMDD.log`, 7 days, 2 MB a day, written by both processes (`OrielLog`, and Qt messages through a message handler). Service lifecycle, foreground changes, every ExoPlayer event (state, play-when-ready and its reason, suppression, audio session and attributes, device, underruns, sink errors, errors with stack), audio output route changes, car connection, media button / controller commands, library connects with latency, and a 10 s heartbeat while playing with a round trip to the Qt core thread and a stall check (thread dump on a stall). Tokens, passwords and url paths are removed. Settings, About, "Share log" sends it with the share sheet; `adb` command in `docs/build-android.md`.
- Phone and tablet reader (Android milestone A6; `qml/mobile/ReaderPage.qml`, design section 9.1): a full-screen reader above the tabs and the MiniPlayer, opened by Read, Read Along and Now Playing, with a self-hiding chrome, tap zones (left third back, right third forward, centre toggles the chrome, no click delay on touch), swipe, long-press word selection that grows by dragging (Copy, Sentence, Highlight, Note), sheets for contents, bookmarks and highlights, search results, reading settings (size, typeface, theme with sepia, line spacing, margins, tap-anywhere-forward), Listen (text to speech), footnotes, link confirmation and highlight notes, a Read Along transport bar (play/pause, skips, jump to audio, play from here, the \"Audio not in text here\" note), the page text for TalkBack, `platform.setKeepScreenOn` (Android JNI, desktop no-op) while Read Along follows playing audio or Listen speaks, and re-pagination on rotation that keeps the place. `ReaderStage` (`qml/components`) is the page shared with the desktop reader, which is unchanged. New reader properties `lineHeight` and `pageText`; the Settings rows for font, theme and keep-screen-on are real. Verified in QML tests and renders only (not on a device).
- Downloads that survive the app being swiped away and the phone sleeping (Android milestone A5): a `dataSync` foreground service in the core process (`DownloadService`) with a progress notification and Pause / Cancel, a persisted resume job (`DownloadResumeJob`, needs an unmetered network while Wi-Fi only is on) that brings the core back after a reboot, a killed process or the Android 15 time limit, automatic retry with backoff after a network loss (resumes with HTTP Range; after 15 minutes a book waits for the network instead of failing), no start before the sign-in is restored (a restart used to burn a 401), a free-space check with a clear message and a 500 MB floor on phones, real free and total device bytes (statvfs), chapters stored at download time so a never-streamed book opens with its chapters offline, a Paused state with Resume on the Downloads page, and `downloads.pause/resume/pauseAll/retryFailed` plus an `error` role over the IPC.
- Backend support for the phone UI (Android milestone A4, glue): `library.itemDetail` / `itemDetailReady`, `library.loading`, `error` and `refresh()`, and the library role `lastUpdate` ("most recent first" on Home, kept current while listening); `downloads.freeBytes`, `deviceBytes`, `wifiOnly` and `waitingForWifi` with a Wi-Fi-only download policy behind a network-monitor interface (Android reads ConnectivityManager); playback settings applied by the core: `player.headsetMode` (headset and car next / previous skip or change chapter, also for MPRIS), `skipBackSec`, `skipForwardSec`, `pauseOnUnplug`, `defaultRate`; a `platform` object with the system font scale and the Android app-info page. All of it works in-process and over the core IPC, and the Settings rows that said "saved now, applied later" are live. Details: `docs/mobile/ipc-protocol.md`.
- Phone and tablet shell (Android milestone A4, M1; `qml/mobile/`): `MobileWindow` with a bottom tab bar (rail on tablets, 600 dp and 840 dp breakpoints), one stack per tab, system back (sheets, then pages), bottom sheets and a snackbar, MiniPlayer, edge-to-edge safe areas, hardware-keyboard shortcuts, and the Home, Downloads (swipe or button to remove with Undo, storage bar, Wi-Fi banner, Remove All), Settings and Sign In pages. Explicit light and dark colour tokens and a font-scale hook in `Theme` (desktop unchanged). `ORIEL_UI=mobile` runs it in a desktop window; `qml/mock/MockMobileMain.qml` and `mockups/render-mobile.sh` run and render it on mock data.
- Phone Now Playing (Android milestone A4): `NowPlayingSheet` with a chapter scrubber (finger-sized thumb and time bubble), a whole-book progress line, a transport row with previous and next chapter and a 72 dp play button, speed sheet (0.75x to 3.0x, 0.05 steps, remembered per book), sleep sheet (minutes, end of chapter, custom, cancel), one-tap bookmark with a Rename snackbar, and a Chapters / Bookmarks sheet; two columns from 840 dp. The chapter and bookmark lists are now components shared with the desktop view, and `Scrubber`, `GlyphButton` and `TransportControls` have a touch mode (48 dp targets, pressed feedback, no hover). Desktop look is unchanged. Previews: `mockups/render_mobile.sh`.
- Android phone UI, library part (milestone A4): `qml/mobile/LibraryPage.qml` (grid or list, Books / Series / Authors switch, filter chips, search with `format:` tokens, sort sheet, library switcher, empty, loading and error states), `GroupList.qml`, the new title page `BookPage.qml` (Continue / Listen, Read, Read Along, downloads, chapters, description, two columns from 840 dp) and the long-press `BookSheet.qml` with the entries of the desktop book menu. Tests in `mockups/tests/tst_mobile_library.qml`; renders in `mockups/mobile/` (`mockups/render-mobile-library.sh`). Design notes: `docs/mobile/android-design.md` 4.3 and 4.4.
- Android Auto, playback side (milestone A3, part B): Oriel declares itself a media app for Android Auto, the car and the media notification get five buttons (skip back 30 s, skip forward 30 s, speed, sleep timer, bookmark; the labels show the current speed and timer), the car's Now Playing shows the chapter, author, book and cover, errors reach the car as readable messages, and a finished book stays paused at its end marked as played. Covers are served to the car by a read-only provider (`content://org.oriel.client.covers/<book id>`, only for the system and car apps) from files the core keeps on disk, so they work offline. Listening progress that could not be uploaded wakes the core again when a network is back. The checks that need Android Auto, the Desktop Head Unit or a car are in `docs/mobile/auto-checklist.md`.
- Android Auto browse, search and resume (milestone A3a): `LibraryCallback` now serves the four tabs (Continue Listening, Recently Added, Library by series and author, Downloads) from `browse.json` in Java, before Qt has started and offline, with completion, progress and download extras, content styles and `content://<id>.covers/<book>` artwork uris. Voice search ("play X", and the empty "play an audiobook") ranks with the core's `LibraryCatalog::search` through a small JNI bridge (`CoreBridge`) and falls back to the snapshot titles while the core boots; `onPlaybackResumption` restores the last book from `lastplayed.json` (never plays on its own). Root hints (limit, offline, recent, suggested), caller validation (Android Auto, Assistant, system), signed-out and not-loaded messages for the car, and a throwaway MediaBrowser harness (`tools/android-harness/a3-harness/browse`). Pure-Java tests in `packaging/android/test/AutoLogicTest.java`.
- Android app, integrated (milestone A2): the real `org.oriel.client` APK runs the existing QML shell as a client of the headless core. The UI process connects to `<filesDir>/core.sock`; the `:core` process hosts the `OrielCore` (Media3 output, media session, Keystore tokens) and the IPC server, parks the last book after a restart and never plays by itself. Swiping the app away keeps playback, the notification and the server sync going, and reopening shows the live position (checked on an emulator; the core side on a Samsung phone). Debug builds (`ABP_DEV_TOKEN`) have test hooks for a locked phone. Results: `docs/mobile/a2-results.md`, build steps: `docs/build-android.md`.
- Core IPC (Android milestone A2): the UI process can drive the headless core over a local socket (`src/app/remote/`, `docs/mobile/ipc-protocol.md`). The UI-side proxies have the same properties, invokables and model roles as the in-process objects, so the QML is unchanged; position is pushed at 4 Hz only while the window is visible; the UI never writes audio progress, gets the auth token on request only and reports a 401 back. `oriel --core` runs the core as its own process and `oriel --remote` runs the UI against it; the normal desktop mode is unchanged.
- Android playback back end (milestone A2, Media3 side): a `MediaLibraryService` in its own `:core` process with ExoPlayer for the audio (gapless file changes, audio focus, headphone unplug, wake lock, token sent as a header instead of in the url), a notification and media session that show the book's chapters and forward every command to the C++ player, and the JNI classes `Media3AudioOutput` and `AndroidMediaSession`. Checked on a phone with a throwaway harness; not wired into the app yet.
- Android headless core host (milestone A2, S2): the service process runs one `OrielCore` on a plain `QCoreApplication` (`abp::android::startCore`, no Activity, no QtQuick), never autoplays on load or after a restart, and records the last book played (`lastplayed.json`, also readable from Java before Qt is up). Tokens live in the Android Keystore (AES-GCM key, ciphertext in app-private files, bound to the account); the in-memory stand-in is gone. Includes the `CoreService` main-thread workaround for Qt 6.12's `QtServiceBase`, `CoreHost.ensureStarted` for a cold start with no Activity, and an on-device test (`tools/android-harness/a2-harness/core/run-tests.sh`).
- Sync correctness (Android milestone A1a): audio positions that the server did not accept (listening offline, failed syncs) are queued on disk and uploaded on sign-in, every minute and before the book starts, with the listening time delivered through `POST /api/session/local`. Conflicts are decided against the last server value this device saw, not the shared `lastUpdate` clock, so another device's audio sync no longer supersedes an offline ebook position and a wrong device clock no longer matters (the HTTP `Date` header gives the skew). An expired playback session (404) is reopened without user action, a 401 keeps offline playback and the queue working, and servers that issue short-lived access tokens with refresh tokens (Audiobookshelf 2.26+) are handled by one refresh and retry. Verified live against Audiobookshelf 2.39.0 (`tests/api/tst_audio_live.cpp`).
- The library is kept on disk (`catalog.json` next to the downloads) and shown at start before the server answers, so the list is there offline. Refreshing replaces it atomically. The file holds titles, authors, series, progress and ids, never the access token.
- Library search API for voice and the car: `LibraryCatalog.search(query)` ranks exact title, title prefix, title words, author, series and narrator, ignoring case and accents, and understands `format:` tokens.
- Android groundwork: the app's non-UI parts are now `OrielCore` (usable with no window, no QML), a single-writer rule for audio progress and sign-in, and a browse-tree snapshot writer (`docs/mobile/browse-snapshot.md`). No change to the desktop UI.
- Read Along holds its place in gaps. Where the word map has no points for more than 20 s (the audiobook is not 1:1 with the text) the page and highlight stay put instead of freezing and then jumping, and `ReaderController.audioInGap` tells the UI. After a gap, a jump forward is one page change; a point far behind the held place is believed only when a second point agrees.
- Read Along shows "Audio not in text here — holding your place" in the reader footer while the audio is in a stretch the book text does not cover (intro, music, narrator notes). The reader stays on its page until the audio rejoins the text.
- One library entry per title. An audiobook and the ebook-only item of the same title (same normalized title and primary author, usually in a separate Ebooks library) show as one entry with headphones and book glyphs, Listen / Read / Read Along in the menu, and "Listened 40% · Read 12%" as status. The library switcher gains "All libraries" (the default with two or more libraries). Type `format:ebook` or `format:audio` in the search box to see one format only. Ebook downloads, reading and progress use the ebook item's id.
- Listen to any ebook: a Listen button in the reader (plain ebooks only) reads the book aloud with the system speech engine (Qt TextToSpeech, optional at build time: `ABP_TTS`). It speaks sentence by sentence from the top of the page, highlights the sentence, turns pages and chapters, pauses and resumes with Space, and offers speed, voice and "stop at the end of the chapter". Turning a page by hand stops it.
- Native Qt 6 / QML desktop client for Audiobookshelf servers (unofficial, MIT).
- Sign in with server address, username and password; access token kept in the OS keychain through QtKeychain.
- Library browsing as grid or list with covers, sort and filter, Authors and Series pages, Continue Listening, search, and a library switcher.
- Playback with chapters, speed, skip, sleep timer, bookmarks (add, rename, delete) and keyboard shortcuts.
- Volume control in the transport bar: a speaker button (muted, low, medium and high glyphs) opens a slider popup with a percentage and a mute toggle. Mouse wheel changes it by 5%; `M` mutes, `Ctrl+Up` / `Ctrl+Down` (Cmd on macOS) change it by 5%. The slider follows a perceptual curve, the level and mute state are remembered, the sleep-timer fade scales with it, and the MPRIS `Volume` property is writable.
- Listening progress synced to the server every 15 seconds and on pause, seek and quit; resume from the server position.
- OS media integration: MPRIS on Linux, Now Playing and remote commands on macOS, SMTC on Windows (Windows code never built or run).
- Offline downloads with a cache-size setting (tested against a mock server only).
- Ebook reader (optional, needs a BookBridge server set under Settings, Ebook sync server): Read Along on Now Playing for books that have an EPUB and a ready word map. Native Qt rich-text pages with chapter list, font size, serif or sans, and auto, light, sepia and dark themes. Follow mode turns to the page the narrator is on and highlights the sentence being read (can be turned off); turning pages by hand pauses it, Jump to audio resumes, and Play from here seeks the audiobook to the top of the page. See `docs/ebook-reader.md`.
- Ebooks as first-class items: an Audiobookshelf item that has an ebook and no audio shows in the library as "Ebook", opens in the reader on a double click or Read, and needs no BookBridge server and no audio. The reading position is saved to Audiobookshelf as an EPUB CFI plus a progress fraction (after a short pause on a page, and when the reader closes), so it resumes where you stopped, also on another Oriel. Only EPUB is read; other formats say so. See `docs/ebook-reader.md`.
- Audiobooks that also have an ebook in Audiobookshelf can be read without BookBridge or a word map: Read in the book's context menu, and a Read button on Now Playing for the loaded book. It opens the plain reader (no audio follow, the narration never moves the page). The position goes to Audiobookshelf as `ebookLocation` / `ebookProgress` only; audio progress and the finished flag are left alone. Read Along stays the way to follow the audio and comes back when the plain reader is closed.
- Offline ebooks: Download / Remove Download in the context menu now work for ebook-only items, and an audiobook's ebook has its own Download Ebook entries. The EPUB is stored in the downloads folder, shows on the Downloads page with an ebook mark, and the reader opens the local file when there is one. With the server unreachable the reader still opens and keeps the reading position on disk; it is uploaded when the server is back, unless Audiobookshelf holds a newer position from another device (compared by the server's `lastUpdate`), in which case that one wins.
- Library kind switch (All / Audiobooks / Ebooks) in the toolbar when the library holds both kinds, and an ebook badge on grid covers for items that have an ebook.
- Reader features (EPUB, with or without audio): search in the book (`Ctrl+F`; case-insensitive over every chapter, scanned in short slices so the window never freezes; a results list with chapter and snippet, matches marked on the page, `F3` / `Shift+F3` or the arrows for next and previous); text selection (mouse drag, double click for a word, triple click for a sentence, long press on touch) with `Ctrl+C` and a small Copy / Highlight / Add note bar; links inside the book (jump with a Back button and `Alt+Left`; short non-heading targets such as footnotes open in a popup, with Go to note) and external `http(s)` links that open in the browser only after a confirmation; bookmarks (toolbar button, `Ctrl+B`) and highlights with optional notes, stored locally in `reader/annotations.json` in the app data directory as EPUB CFIs plus a layout-independent offset, so they survive font and window changes. Listed under Contents, in the Bookmarks and Highlights tabs. See `docs/ebook-reader.md`.
- Portable mode (`oriel.portable`), light and dark themes following the system.
- Packaging scripts for AppImage, dmg and Windows installer/zip (the macOS dmg script has been run by hand; the Windows installer and zip are built in CI but have not been started on a clean Windows).
- Test suites for the EPUB reader (zip and deflate, layout and pagination, sentence splitting, word-map alignment, BookBridge client, reader controller), the API client, models, session, player, audio output, MPRIS, macOS media session, downloads and an end-to-end flow, all against fixtures and mock servers.

### Changed (since 0.1.0)

- Phone: tapping a tile on Home (Continue, Downloaded) no longer starts the book. It loads the title paused at its saved position and opens the full-screen Now Playing (`win.openBookPlayer`); ebook-only titles still open their page. Cards are announced as "Open ...".
- Phone Now Playing: new **Read** tile (fifth in the action row) whenever the loaded title has an ebook; it opens the reader at the reading position without following the audio (the wide Read Along button stays for titles with a word map). Tile captions shrink to fit instead of clipping.
- Phone Now Playing: the chapter and whole-book bars read as one unit. Same width and edges, each with its own times (chapter: elapsed and remaining; book: quieter, with a Chapter / Book caption), tighter gap between the bars, more room before the transport row, and the chapter title can wrap to two lines.
- The Android persistent log no longer fills with Qt's "Case insensitive sorting unsupported in the posix collation implementation" and "Numeric mode unsupported" warnings.
- The build needs the QtWebSockets module (`aqt install-qt ... -m qtwebsockets` for the Android kit).
- Phone UI polish from the first look on a real phone: Now Playing no longer shows an empty strip under the status bar, the close chevron and the transport buttons no longer sit on grey squares (touch buttons hide the style's own plate; Android and iOS always use the Basic Quick Controls style), Home has no big gap between shelves (one status line under each cover), covers are requested at screen size from the server (`?width=`) with smoothing and mipmaps, the empty-state action is 48 dp tall, a selected library filter chip scrolls into view, and the unused `LibrarySwitcher` is gone (the Library page uses `LibrarySheet`).
- The offline listening position is no longer kept in the settings file; it lives in the position queue (an older saved value is still read once).
- The toolbar All / Audiobooks / Ebooks switch is gone (replaced by merged entries and `format:` search tokens). The menu entry "Play" is now "Listen".

### Fixed (since 0.1.0)

- Phone: the snackbar is now drawn above the full-screen reader and the sheets (Now Playing included); it used to be hidden behind them, so a message shown while one of them was open was never seen.
- Android: playback that sat in "playing" with a frozen clock, deaf to play and pause (found in a car on wireless Android Auto). The Media3 service, and with it the ExoPlayer, is destroyed a while after a pause, but the C++ core lives on and still believes its audio source is loaded; the next play from the car or the notification went to an empty new player. `PlayerBridge` now remembers the source and position across the service's life and puts it back on a new player (and tells the core when there is truly nothing to play). The service also goes foreground before queued commands run, so the audio focus request is made by a foreground app (Android 17 audio hardening ignores focus requests from background apps), and stays foreground for 10 minutes after a pause so Samsung's freezer does not freeze the core process before the head unit resumes. The UI now pings the core and reconnects (and restarts the core service) when it stays silent for 15 s instead of waiting for ever. The car browse root is allowed for every Android Auto / system caller and logged with its latency.

### Known limits

See [docs/known-gaps.md](docs/known-gaps.md): password sign-in, real keychain restore, downloads and self-signed TLS are unverified against a real server; no signing or notarization on any platform; the logo is a placeholder.
