# Android Auto: hands-on checklist

For the maintainer. Written 2026-12-18 with milestone A3. Design: `android-design.md` section 16 (16.9 is the quality list, 16.13 is what was built). Browse tree and voice search come from the other half of A3 (`LibraryCallback`, `docs/mobile/browse-snapshot.md`); this file covers the whole car experience because you test it as one thing.

Legend for every row: **DONE-HEADLESS** the agent checked it on the Samsung phone without Android Auto (`dumpsys media_session`, a `MediaBrowser` client, `content read`), so the service side works; **YOU** needs the Desktop Head Unit (DHU), Android Auto itself or a car, and nobody has seen it yet; **COMPILED** built and read, not exercised.

## 0. What was checked without Android Auto

| What | State | How |
|---|---|---|
| Manifest has the Auto meta-data, `automotive_app_desc.xml` (`<uses name="media"/>`), both service intent filters, `exported`, foreground type `mediaPlayback` | DONE-HEADLESS | `aapt2 dump xmltree` of the debug APK, plus the service binding from a second app |
| A `MediaBrowser` client connects, gets the root, the playback state, the queue (one item per chapter, 39 for the test book) and the metadata (chapter title, author, book title as album, `ART_URI`, media id `book:<id>`) | DONE-HEADLESS | `tools/android-harness/a3-harness/session` (see section 5) |
| Five custom actions arrive in order: Back 30 s, Forward 30 s, Speed, Sleep timer, Bookmark | DONE-HEADLESS | `dumpsys media_session` and the probe |
| Pressing them reaches the core and the labels follow: speed 1x to 1.25x to 1.5x, sleep timer "Sleep in 15 min" then 30 min, forward 30 s moved the position by 30 s, bookmark label "Bookmarked" for about 3 s | DONE-HEADLESS | probe `custom:<action>`; the test bookmark and progress were removed from the server |
| `content://org.oriel.client.covers/<bookId>` returns the cover (512x512 JPEG, 25 KB) to the shell, is a 404 for an unknown or malformed id, and a normal app (the probe) is refused with a `SecurityException` | DONE-HEADLESS | `adb shell content read --uri ...`, probe `art` |
| Covers of the browse tree are on disk after the first catalog load | DONE-HEADLESS | `run-as ... ls files/covers` |
| `CarState` finds the Android Auto host provider and reports "not connected" outside a car | DONE-HEADLESS | logcat tag `OrielCar` |
| Foreground notification with the transport buttons while playing | DONE-HEADLESS | `dumpsys notification` (channel `oriel_playback`, category transport, ongoing while playing) |
| `PendingSyncJob` is scheduled when playback stops with a dirty upload queue | DONE-HEADLESS | `dumpsys jobscheduler` (the job ran no code while the phone was in Doze, see 16.13) |
| Error mapping (sign-in, network, other), end-of-book state with the completion mark, the job body | COMPILED | not triggered on the device |
| Everything below | YOU | |

## 1. One-time setup on the phone

1. Android 10 or later with Android Auto updated (Play Store). Phone and computer with USB debugging authorised.
2. Android Auto developer mode: Settings, Apps, Android Auto (or the Android Auto settings screen), scroll to the version line, tap it 10 times, confirm. Open the three-dot menu, "Developer settings".
3. In Developer settings turn on **Unknown sources**. Without it a sideloaded build is not trusted by Android Auto: the tile can be missing, or tapping it only shows "Opened on the phone" instead of the car media screen (the same happens on a wireless head unit). Also true for a build installed with `adb install` after a Play version was removed. Media apps cannot draw their own full-screen UI on Android Auto (the host renders its templates from the browse tree and the session), so there is nothing to fix on our side when this setting is off (needed for a sideloaded debug or release APK to appear in the car; apps from Play do not need it). Optional: "Application mode: Developer".
4. Install the build you test: `adb install -r android-build-debug.apk` (`docs/build-android.md`). Open Oriel once, sign in, and download one short book so the offline tests have something. A debug build with `ABP_DEV_TOKEN` is for headless tests only; for the car tests build without it.
5. Android Auto must list Oriel: in Android Auto settings, "Customize launcher", tick Oriel if it is hidden.

## 2. Desktop Head Unit (DHU)

Install: Android Studio, SDK Manager, SDK Tools, "Android Auto Desktop Head Unit Emulator". It lands in `$ANDROID_HOME/extras/google/auto/`. On Linux it needs glibc 2.32+ and libc++ / libc++abi. The phone must be attached to the machine that runs the DHU, and that machine needs a display.

Start, wireless-free, over adb (the usual path):

    # on the phone: Android Auto, three-dot menu, Developer settings, "Start head unit server"
    adb forward tcp:5277 tcp:5277
    $ANDROID_HOME/extras/google/auto/desktop-head-unit

Or in accessory mode over USB (DHU 2.x, recommended when the TCP route is flaky): `desktop-head-unit --usb`.

Options and console (type in the DHU terminal; commands I could confirm from the docs are marked *docs*, the rest are from the DHU help and should be checked with `help`):

- `-i rotary` start with rotary input instead of touch (*docs*); run the whole checklist once in each.
- Screen sizes: pick the 800x480, 1280x720 and 1920x1080 config files shipped in the DHU's `config/` folder (file names vary by version).
- `day` / `night` switch the theme (*docs*: `night`).
- `restrict all` turns driving restrictions on (the car locks down text and lists), `restrict none` or the DHU's matching command turns them off (*docs*: `restrict all`).
- `keycode media_play_pause`, `keycode media_next` and so on send media keys (*docs*: `keycode media_play_pause`).
- `mic play file.wav` plays a prerecorded voice query, `mic begin` listens to the computer microphone (*docs*).
- `focus audio off` and `focus audio on` simulate losing and regaining audio focus (*docs*: `focus audio off`).
- `screenshot` saves the head unit screen (*docs*), `sleep <n>` waits when you script a run from stdin (*docs*).
- `playbackstatus = true` in the DHU config opens a window with the session's playback status (*docs*).

Watch the phone log while you test: `adb logcat -s OrielService OrielCore OrielNative OrielCar OrielCovers OrielSyncJob`.

## 3. DHU test list (everything YOU)

Mark each row with the date, the DHU size and touch or rotary.

Browse and playback (from the quality list in 16.9):

- B1 The app appears in the Auto launcher with the Oriel name and a white monochrome attribution icon (not the coloured launcher icon, not a black square).
- B2 Four tabs, short labels, white tintable icons: Continue Listening, Recently Added, Library, Downloads. Each tab loads in under 10 s from a cold service (force stop the app first: `adb shell am force-stop org.oriel.client`), once with the phone online and once with Wi-Fi and data off.
- B3 Cover art shows in lists and the grid, and on Now Playing. If covers are blank, check `adb logcat -s OrielCovers` for "not allowed" (the caller check in `CoverProvider`, see 16.13: relax it if Android Auto is refused) and run `adb shell content read --uri content://org.oriel.client.covers/<id>` to rule out the file.
- B4 Play from each tab: the book resumes at the saved position, never at 0, and does not start by itself on connecting (no-autoplay, MA-1: connect, wait a minute, nothing plays; disconnect and reconnect, same).
- B5 Now Playing shows: the chapter title as the title, the author, the book title, the cover, a chapter-relative seek bar. Skipping to the next or previous chapter works, the queue lists the chapters (try a 100-chapter book), the playing chapter is marked.
- B6 Browse list progress: the playing book's row shows the now-playing mark and the progress bar follows live (the media id of the playing item is the book's browse id; this is the 16.11 item to confirm).

Buttons (A3b):

- P1 Count the custom buttons on the playback screen and what goes into the overflow. Expected five, in the order Back 30 s, Forward 30 s, Speed, Sleep timer, Bookmark; note how many fit before the overflow (the number is not in Google's docs).
- P2 Each button works and its label or icon changes: Speed cycles 1x, 1.25x, 1.5x, 1.75x, 2x; Sleep cycles 15, 30, 60 minutes, end of chapter, off and the label shows what is set; Bookmark shows "Bookmarked" for about three seconds (check the bookmark exists in the phone app afterwards); Back and Forward move by 30 s.
- P3 The previous and next chapter slots stay in place for a one-chapter book and on the first and last chapter (reserved slots).
- P4 Sleep timer end stops the audio (use 15 minutes, or on a debug build the dev command, or wait).
- P5 Count the items shown per level (Library tab with more than 100 series: letter buckets appear above 100).
- P6 At the end of a book: it stays paused at the end, the browse row shows it as played, pressing play starts again from the top. No error and no disabled controls.

Voice (needs the DHU microphone or `mic play`), from 16.4 (A3a):

- V1 "Play <exact title> on Oriel", a series name, an author, the empty "Play an audiobook on Oriel", a misspelt title, a title that does not exist (a spoken error, no crash).
- V2 "Pause", "next chapter", "skip forward 30 seconds", "go back 30 seconds".

Driving restrictions and interruptions:

- D1 `restrict all`: nothing else is reachable, no keyboard or text anywhere, buttons still work, lists are short.
- D2 `focus audio off` pauses, `focus audio on` does not resume by itself unless it should; a navigation prompt (Google Maps running on the phone) pauses or ducks the book and it continues afterwards.
- D3 Day and night themes both readable (contrast, icons).

Startup and error scenarios (16.7):

- S1 Cold start: force stop, then connect the DHU. Tree appears, no crash.
- S2 Signed out: sign out in the phone app, connect. The car shows the "Sign in to Oriel on your phone. Only look at your phone when it is safe to do so." message, not an empty list and not a crash.
- S3 Clear app data (`adb shell pm clear org.oriel.client`), connect: same as S2.
- S4a (A5, adds to S4) Downloads tab follows the phone: download a book on the phone, the Downloads tab shows it within a few seconds with the head unit open (browse.json is rewritten two seconds after a download completes or is removed and the service notifies the open list); remove it on the phone, it disappears. Verified on desktop by `tst_core snapshotFollowsDownloadsCompleteAndRemove`; the Java notification (`LibraryCallback` file observer) was verified in A3, not re-run in A5.
- S4 Aeroplane mode with a downloaded book: Downloads tab complete, Continue filtered to downloaded books, playing works, no spinner. Progress made offline uploads after reconnecting (check the server position after a few minutes with the phone locked; this is the `PendingSyncJob` path: `adb logcat -s OrielSyncJob`, `adb shell dumpsys jobscheduler | grep -A3 oriel`).
- S5 Streamed book with the network cut mid-playback: a readable error on the car screen (network message), pressing play after the network returns works.

Media Controller Test (the `android-media-controller` project, `developer.android.com/media/optimize/mct`): install it, give it the Notification Listener permission, connect to Oriel, run the one-click verification tests (play, play from search, play from media id, pause, skip, seek, browse, search). A debug-only change to the package allow-list in A3a's `onGetLibraryRoot` may be needed to let its package in.

## 4. Real car trip list (one drive, the maintainer's car)

Use an internal-track or sideloaded build; read section 6 first. Phone connected by cable or wirelessly as usual.

1. Connect: Oriel is in the app list, nothing plays by itself.
2. Continue Listening, tap the book: it resumes where the phone left off. Cover, title, chapter, author correct.
3. Steering-wheel buttons: play/pause, next and previous (chapter). Hold-to-skip behaviour is car-specific; note what your car does.
4. Back 30 s and Forward 30 s, speed, sleep timer, bookmark from the car screen; check the bookmark on the phone later.
5. Voice: "Hey Google, play <title> on Oriel", "read my audiobook on Oriel" (Gemini or Assistant).
6. Navigation prompt from Google Maps while it plays: the book pauses or ducks and continues.
7. A phone call: the book pauses and does not restart by itself.
8. Tunnel or dead zone with a streamed book: error message, recovers. With a downloaded book nothing happens.
9. Park, switch off, switch on again within a minute and after an hour: no autoplay, the last book is the one offered.
10. At home: the position uploaded to the server (open the book in another client).
11. Note the battery and how warm the phone gets over the drive.

## 5. Headless tools used (for repeating the A3b checks)

- Probe app `tools/android-harness/a3-harness/session`: `./build.sh` makes `/tmp/a3probe/probe.apk`; install it and drive it with `adb shell am start-foreground-service -n org.oriel.a3probe/.Probe --es cmd <dump|play|pause|next|prev|custom:org.oriel.action.SPEED|children:<id>|art|skipq:<n>>`; read `adb logcat -s A3PROBE`. Force-stop the probe between runs after the app was reinstalled.
- `adb shell dumpsys media_session`, `adb shell dumpsys notification --noredact`, `adb shell cmd media_session dispatch <key>`.
- `adb shell content read --uri content://org.oriel.client.covers/<bookId> > cover.jpg`.
- Debug build (`-DABP_DEV_TOKEN=ON`) dev commands: `docs/build-android.md`. Uninstall or replace that build before giving the phone back: `adb uninstall org.oriel.client`.

## 6. Play Console: Android for Cars (manual review)

Do these in order; the first upload to the production listing should come after the DHU list above is green, because once the car declaration is made, updates are held until the car review passes (16.9).

1. Use Internal App Sharing or the internal testing track for everything before the review passes. Do not prototype Android Auto on the production listing.
2. Play Console, the app, Release, Setup, "Advanced settings", "Android form factors" (the exact menu names change: look for "Form factors" or "Android for Cars"). Add Android Auto and choose the media category.
3. Declare the app as a media app for cars (the manifest already carries `automotive_app_desc.xml` with `<uses name="media"/>`).
4. Make sure the listing has what the car review needs: privacy policy URL, a working demo account or instructions for the reviewers (an Audiobookshelf server they can reach, with a user and one short book: tell them it needs a server address), screenshots if asked.
5. Upload the release build (the same AAB as the phone app; there is no separate Auto build). Release builds must not contain `ABP_DEV_TOKEN`.
6. Submit; the Play review email arrives at the Console account address. The car review is extra and manual: failures come by email.
7. Fix what the email lists against the quality items (16.9: MA-1 autoplay, VC-1 voice, DR-1/2/3 delays, SA-1 animation, ST-1 scrolling text, VD-1..3 contrast and icons, GB-1 disabled elements, VI-1 sign-in message, EP-1/2 state restore), re-test on the DHU, resubmit.
8. After approval, updates flow normally again.

Sources: `developer.android.com/training/cars/testing/dhu`, `/training/cars/testing`, `/docs/quality-guidelines/car-app-quality` (read 2026-12-18). The Play Console menu names above are from memory and need checking in the Console.

## 7. When the car says "Opened on the phone" or the tile does nothing

1. Unknown sources (section 1, step 3) is off, or was reset by an Android Auto update. Check this first.
2. Read the log (`docs/build-android.md`, "Persistent log"): a tap should produce `connect from com.google.android.projection.gearhead ... accepted in N ms` and `getLibraryRoot ... in N ms` (`OrielLibrary`). No `connect` line means Android Auto never bound the service (setting, or the app is not recognised as a media app); a `DENIED` or `rejecting controller` line means the caller check refused it (the package is in the log; Android Auto packages, trusted system controllers and the auto companion are always allowed); a root that took seconds points at the core or the process being frozen (`OrielService` lines near it).
3. `adb shell cmd media_session list-sessions` and `dumpsys media_session` show the session and its state while the phone is projecting.
