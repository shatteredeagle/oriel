# Android emulator smoke test

Runs Oriel in a headless Android emulator against a mock Audiobookshelf server. Main purpose: the login must survive `adb install -r` of a newer build over the old one. No phone needed.

    tools/emulator-smoke/run.sh                 # builds A and B once (about 15 min cold), boots the AVD, runs everything, shuts the emulator down
    tools/emulator-smoke/run.sh --no-build      # APKs already in ~/.cache/oriel-emu/apks
    tools/emulator-smoke/run.sh --reuse-emulator  # use an emulator-5554 that is already running (faster loops; leaves it running)
    tools/emulator-smoke/run.sh --new-only --only 8,9   # skip S1-S7; run just the listed round-3 scenarios (S8-S11)

    tools/emulator-smoke/run.sh --api 28        # minSdk: Android 9 (AVD oriel_smoke_api28, image and AVD are created on first use)
    ORIEL_EMU_PORT=5560 MOCK_PORT=8187 tools/emulator-smoke/run.sh ...   # beside another emulator / mock (default 5554 / 8099)

`--api N` (or `ORIEL_EMU_API=N`) picks the Android release; the x86_64 APKs are the same for every API. Build with `JOBS=6 tools/emulator-smoke/build-apks.sh` (set `ORIEL_EMU_BUILD`/`ORIEL_EMU_APKS` to keep a private build dir and APK dir).

Output: `~/.cache/oriel-emu/out/<timestamp>/` with `summary.txt`, `run.log`, a screenshot per step (`s3-after-update.png` ...), mock request logs and the app's own log files. Exit code 0 means every check passed.

## Needs

- Android SDK with `emulator`, platform-tools and the `system-images;android-34;google_apis;x86_64` image; `/dev/kvm`.
- The AVD `oriel_smoke` in `ANDROID_AVD_HOME=~/.cache/oriel-emu/avd` (create once, then it is wiped on every run):
  `avdmanager create avd -n oriel_smoke -k "system-images;android-34;google_apis;x86_64" -d pixel_5`, then set `hw.gpu.mode=swiftshader_indirect` and `hw.ramSize=3072` in its `config.ini`.
- Python 3 and `tesseract` (the English data is fetched into `~/.cache/oriel-emu/tessdata` if the system has none). Screens are checked by OCR because Qt Quick exposes no UI tree to `uiautomator`.
- Qt 6.12.1 android_x86_64 kit, NDK and JDK as in `docs/build-android.md`. `build-apks.sh` builds into `~/.cache/oriel-wt-emu` with `-DABP_DEV_TOKEN=ON`: A is version 0.2.0 (code 200), B is the same sources as 0.2.1 (code 201), both signed with the same debug key.

Everything the script does to a device goes through `adb -s emulator-5554`. It refuses to start when that serial is already in use (unless `--reuse-emulator`) and never addresses another device.

## Scenarios

1. First run: install A, expect the first sign-in step, "Where is your server?".
2. Seeded sign-in: `files/dev-seed.json` (token without refresh token) is written with `run-as`, the app starts, the Home page and library load (OCR, mock request log, `dev-cmd status`).
3. Update: `adb install -r` build B over A, relaunch, expect no sign-in page, the library, and a fresh items request to the mock.
4. Offline: stop the mock, relaunch, the cached library still opens and the user is still signed in.
5. Sign out via Settings: the sign-in form appears with no password or token on screen or in the app's ini/prefs files, and it stays signed out after a restart.
6. Typed sign-in through the three steps (address, "Connected", username and password; the mock is a direct server, there is no gateway scenario) so the app holds a refresh token, then the mock expires every access token, then `install -r` B: the app must refresh (`POST /auth/refresh`) and load the library without asking to sign in again.

7. Services (R2-6, meaningful on API 28): reinstall B and seed a sign-in; `am start-foreground-service` the PlaybackService (must reach `startForeground`), send `KEYCODE_MEDIA_PLAY_PAUSE`, then `dev-cmd dl <bookId>` for a book whose three mock audio files download. After each step: no `FATAL EXCEPTION` / `NoSuchMethodError` in logcat and the `:core` process keeps its pid; the DownloadService must show up in `dumpsys activity services`.

8. Playback (R3P-1/2/21, R3S-2; needs the mock's synthetic audio, which `run.sh` starts): `dev-cmd play <book>` loads and plays from the saved position (the source is in the player before Play); the end of a file hands over to the next one; the access token is expired and refreshed and the player's next range request (a seek) must carry the new token and no stream request may be served with the old one; a same-origin redirect of the stream url is followed with its credentials, a redirect to another origin (second mock on another port) is refused and the second mock sees no request at all.
9. Cold starts (R3P-8/9/13): after a force-stop the parked book starts no PlaybackService and no notification; the first Play starts it and restores the remembered source; a Play kept while the core was not ready (`dev-cmd pendplay`) is replayed, a following Pause cancels it; a `play` written at process start (service-only start, as a car does) waits for the session and plays that book.
10. Downloads (R3P-17, R3P-2): a download started with an expired token refreshes once and finishes; while a slow download runs, DownloadService is foreground (type dataSync on API 29+), the `oriel:downloads` partial wake lock is held and the progress notification shows; afterwards the service stops, the lock is released and a result notification stays.
11. Package trust (R3S-15): `dev-cmd pkgverify <pkg>` asks PackageVerifier. A sideloaded stub APK (tools/emulator-smoke/stub-apk.sh, throw-away key) under an allow-listed Auto package name is refused; the preinstalled Google and system packages on the allow-list are accepted (this needs the manifest's `<queries>`: on Android 11+ the lookup of an undeclared package fails); a system package that is not on the list and an unknown package are refused. The accepted-by-Google-certificate branch is not reachable on an emulator (no Google private key); it is covered by AccessPolicyTest.

12. Ebook (the UI process's own AbsClient): the mock lists an ebook-only book ("Dungeon Anachrist Cookbook") and an audio+ebook pair (`POST /__mock/ebooks?on=1`); Read opens the book. Then every access token expires and the audio+ebook pair is opened in the reader: the UI process's request is refused (401), the core renews the session, and the reader must ask again by itself and open the book, not show "Cannot download the book" (before the fix the user had to tap Retry after every idle hour).

13. Server marker (docs/sync.md "The server marker"): the book plays, the mock's `/api/me` reports another device 3000 s ahead (`POST /__mock/progress?id=<item>&sec=N`; no `id` forgets it), `dev-cmd catchup` is the pull a foreground does. The core must expose `serverPos` in `dev-cmd status` (about N) without moving the listener, the amber flag (`flag.py`, the colour of `Theme.serverMarker`) must be on the Now Playing progress bar in a screenshot, tapping it must seek there and the flag must go. The first sync of a playing book (15 s) clears the marker by design, so the scenario re-arms the pull before each step.

## Mock server

`mock_abs.py` (stdlib only, `--port 8099`) serves `fixtures/`: `/ping`, `/login` (password `smoke-password`), `/auth/refresh`, `/api/me`, `/api/libraries`, `/api/libraries/<id>/items`, covers (1x1 PNG), item detail. Control: `GET /__mock/log`, `POST /__mock/expire|revoke|reset|reset-log`, `POST /__mock/audio-mode?mode=direct|redirect-same|redirect-cross&target=URL`, `POST /__mock/file-delay?ms=N`, `POST /__mock/ebooks?on=1|0`. The emulator reaches the host as `http://10.0.2.2:8099`. Audio: `--synth` serves a silent 16-bit WAV as long as each track of `fixtures/play-session.json` (Range supported), `--audio FILE` serves a real file instead, `--audio-auth` makes the track urls need a valid bearer token, `--seed-refresh T` makes T a valid refresh token (the `refresh` field of `dev-seed.json`). Request log entries are written when a stream starts, not when it ends. `run.sh` starts a second mock on `MOCK_PORT2` (8188) for the cross-origin redirect.

## Limits

- The headless swiftshader renderer tears and clips some frames (see the screenshots); assertions use words, not pixels.
- Tap coordinates for the sign-in form and the sign-out confirm button assume the AVD's 1080x2340 screen.
