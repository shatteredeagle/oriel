# Android emulator smoke test

Runs Oriel in a headless Android emulator against a mock Audiobookshelf server. Main purpose: the login must survive `adb install -r` of a newer build over the old one. No phone needed.

    tools/emulator-smoke/run.sh                 # builds A and B once (about 15 min cold), boots the AVD, runs everything, shuts the emulator down
    tools/emulator-smoke/run.sh --no-build      # APKs already in ~/.cache/oriel-emu/apks
    tools/emulator-smoke/run.sh --reuse-emulator  # use an emulator-5554 that is already running (faster loops; leaves it running)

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

1. First run: install A, expect the "Connect to your server" page.
2. Seeded sign-in: `files/dev-seed.json` (token without refresh token) is written with `run-as`, the app starts, the Home page and library load (OCR, mock request log, `dev-cmd status`).
3. Update: `adb install -r` build B over A, relaunch, expect no sign-in page, the library, and a fresh items request to the mock.
4. Offline: stop the mock, relaunch, the cached library still opens and the user is still signed in.
5. Sign out via Settings: the sign-in form appears with no password or token on screen or in the app's ini/prefs files, and it stays signed out after a restart.
6. Typed sign-in (so the app holds a refresh token), then the mock expires every access token, then `install -r` B: the app must refresh (`POST /auth/refresh`) and load the library without asking to sign in again.

7. Services (R2-6, meaningful on API 28): reinstall B and seed a sign-in; `am start-foreground-service` the PlaybackService (must reach `startForeground`), send `KEYCODE_MEDIA_PLAY_PAUSE`, then `dev-cmd dl <bookId>` for a book whose three mock audio files download. After each step: no `FATAL EXCEPTION` / `NoSuchMethodError` in logcat and the `:core` process keeps its pid; the DownloadService must show up in `dumpsys activity services`.

## Mock server

`mock_abs.py` (stdlib only, `--port 8099`) serves `fixtures/`: `/ping`, `/login` (password `smoke-password`), `/auth/refresh`, `/api/me`, `/api/libraries`, `/api/libraries/<id>/items`, covers (1x1 PNG), item detail. Control: `GET /__mock/log`, `POST /__mock/expire|revoke|reset|reset-log`. The emulator reaches the host as `http://10.0.2.2:8099`. No audio stream is served, so playback is not covered.

## Limits

- The headless swiftshader renderer tears and clips some frames (see the screenshots); assertions use words, not pixels.
- Tap coordinates for the sign-in form and the sign-out confirm button assume the AVD's 1080x2340 screen.
