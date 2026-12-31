# Android release readiness (A7): what was verified, what is left

Checked 2026-12-20 on a Linux desktop with `scripts/build-android-release.sh` (Qt 6.12.1, NDK r30, Gradle 9.5.1, AGP 9.2.1, bundletool 1.18.1) on `master` plus the A7 changes. The artifacts were signed with a throw-away key, not an upload key.

## Verified

| Check | Result | How |
|---|---|---|
| Release APK and AAB (`bundleRelease`) build | yes, arm64-v8a. APK 102 MB (uncompressed native libs), AAB 44 MB, universal APK from the AAB about 39 MB download | `scripts/build-android-release.sh` |
| AAB valid | `bundletool validate` clean; `build-apks --mode=universal` works | bundletool |
| Package, version | `org.oriel.client`, versionName `0.2.0`, versionCode `200` | `aapt2 dump badging` |
| SDKs | minSdk 28, targetSdk 36, compileSdk 37 | same |
| ABI | arm64-v8a only | same |
| 16 KB page size | all 94 native libs have 16 KB LOAD alignment, `zipalign -P 16` passes | `readelf`, `zipalign -c -P 16` |
| Launcher icon | adaptive icon with background colour, foreground, monochrome (Android 13 themed icons) and round variant; label "Oriel" | `aapt2 dump xmltree` |
| Notification and car attribution icon | monochrome vector, headphones | `res/drawable/ic_oriel_notification.xml` |
| Signing | with a keystore (properties file or `ORIEL_KEYSTORE_*`) the APK (v2) and AAB are signed; without one both are unsigned and the build says so | `apksigner verify`, `keytool -printcert -jarfile` |
| Java tests | `packaging/android/test/run.sh` passes, including the new `UnplugSettingTest` | JDK 21 |

Not built or run: the iOS target, desktop `ctest` (nothing outside the Android build was changed except `oriel_core.cpp` and `media3output.*`, guarded by `Q_OS_ANDROID`), a real device run of the new artifacts (nothing was installed on a phone).

## Permissions

The merged manifest has exactly these:

| Permission | Needed for |
|---|---|
| `INTERNET`, `ACCESS_NETWORK_STATE` | server access, Wi-Fi-only downloads |
| `FOREGROUND_SERVICE`, `FOREGROUND_SERVICE_MEDIA_PLAYBACK` | the Media3 playback service and `CoreService` |
| `FOREGROUND_SERVICE_DATA_SYNC` | `DownloadService` |
| `POST_NOTIFICATIONS` | playback and download notifications (Android 13+) |
| `WAKE_LOCK` | ExoPlayer wake mode while playing |
| `ACCESS_WIFI_STATE`, `CHANGE_WIFI_MULTICAST_STATE` | Casting: NsdManager browses `_googlecast._tcp` for the device picker (normal permissions, no prompt) |
| `RECEIVE_BOOT_COMPLETED` | required by `JobInfo.setPersisted(true)` of `DownloadResumeJob` (no boot receiver exists) |
| `org.oriel.client.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION` | added by androidx.core for non-exported receivers; app-private |

**Trimmed in A7:** before, the build added `CAMERA`, `RECORD_AUDIO`, `BLUETOOTH`, `MODIFY_AUDIO_SETTINGS`, `READ_EXTERNAL_STORAGE`, `WRITE_EXTERNAL_STORAGE` (Qt Multimedia's blanket list, inserted by androiddeployqt through the manifest placeholders) and a duplicate `ACCESS_NETWORK_STATE`. The manifest no longer has the two placeholder lines, so nothing is inserted. After every Qt upgrade run `aapt2 dump badging <apk> | grep uses-permission` and compare with the table. If a future feature really needs one (casting needs local-network access, `docs/cast-design.md`), add it by hand with its reason here.

Also: the app label was the target name "oriel"; it is now `@string/oriel_app_name` ("Oriel").

## Foreground services and the notification flow

- `org.oriel.PlaybackService`: `foregroundServiceType="mediaPlayback"`, calls `startForeground(..., FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK)`. `org.oriel.core.CoreService` declares `mediaPlayback` too but never calls `startForeground` (the playback service owns the notification). Both are in `:core`.
- `org.oriel.DownloadService`: `dataSync`, `startForeground(..., FOREGROUND_SERVICE_TYPE_DATA_SYNC)`. Android 15 limits `dataSync` to about 6 hours in 24; the service handles the timeout and `DownloadResumeJob` restarts it (A5, device-tested in `docs/mobile/a2-results.md` and the A5 notes).
- Starting from the background: `PlayerBridge.ensureService` uses `startForegroundService` only for a user-triggered playback command; boot and background starts of these services are not used.
- `POST_NOTIFICATIONS`: not asked at first launch (review U6). The UI shows a one-line explanation at the first Play or first download and then calls `UiLauncher.requestNotifications` (Android 13+); it asks at most once per install unless the user later triggers it again from a new Play/download. If the user says no, playback still runs (a foreground service stays visible in the Task Manager) but the notification is hidden. Known limit: after two refusals the dialog does not return; the Settings page for notification permission is not linked yet (UI work, left to the UI owner).
- **Play Console declaration** (App content, Foreground service permissions) is required for `FOREGROUND_SERVICE_MEDIA_PLAYBACK` and `FOREGROUND_SERVICE_DATA_SYNC`. Text to paste:
  - media playback: "Oriel plays audiobooks. The foreground service is the media session service that keeps playback, the lock-screen controls and Android Auto working when the app is not on screen."
  - data sync: "The user starts a download of an audiobook or ebook from their own server. The foreground service keeps the transfer running with the screen off, shows progress with Pause and Cancel, and stops when the downloads finish."
  - Each needs a short screen-recorded video (start playback, lock the phone, show the notification; start a download, show the progress notification). **Owner records them.**

## Data safety facts

Covered in `data-safety.md`. The permission table above shows no location, contacts, camera, microphone or files access; no advertising ID permission; the dependencies are Qt, androidx.core and Media3 only.

Cleartext (decision, review A3): `network_security_config.xml` keeps `cleartextTrafficPermitted="true"` for all hosts. Reason: Audiobookshelf servers are mostly plain http on a LAN and the user types the address, which can be any name or IP. Android's static config cannot say "the host the user entered": `domain-config` matches literal domain names only (no CIDR ranges, no IP wildcards, no `.local` suffix for mDNS names) and cannot change at run time, so any fixed list would break most home setups. ExoPlayer's HTTP stack is what enforces the policy (Qt's own sockets ignore it). Mitigations in the product: the sign-in page shows a visible warning for `http://` addresses (`qml/mobile/onboarding/OnboardingPage.qml`), and the privacy policy states it. Data safety form: answer "Is all data encrypted in transit": **No**, with the explanation "plain http is allowed only for a server address the user types in; https is used when the user enters https". If Play objects, the follow-up is a run-time check in an own ExoPlayer `DataSource` (allow clear text for the user's host only) together with `cleartextTrafficPermitted="false"`; that needs design and a device test.

Backup (review A2): `android:allowBackup="false"` plus `fullBackupContent` and `dataExtractionRules` that exclude every domain, so the vault ciphertext, offline queues, catalog and settings are in neither cloud backup nor device transfer. Data safety: nothing is backed up by the app.

## R8 / ProGuard

`packaging/android/proguard-rules.pro` keeps `org.oriel.**` (manifest components, the `NativeBridge` and `CoreBridge` natives that C++ registers by name, and static calls from C++ through `QJniObject`), the Qt Android classes and the Media3 session service classes; Media3 and androidx bring their own consumer rules. `ORIEL_MINIFY=1` turns R8 on for the release build: it builds (AAB 42 MB instead of 44 MB, a mapping file in `outputs/mapping/release/`). It is **off by default** because the saving is small and a missing keep rule would only show at run time in the JNI paths; before enabling it for the Play build, install a minified build and run the checks of `docs/mobile/auto-checklist.md` section 0 plus a download and a sleep timer. Upload `mapping.txt` with the AAB (Play Console does it with the bundle) so crash stacks are readable.

## "Pause when headphones are unplugged" (the `pauseOnUnplug` hook)

Before: `PlayerBridge` always built ExoPlayer with `setHandleAudioBecomingNoisy(true)`, so the app paused on unplug even with the setting off, and `PlayerController::audioBecomingNoisy()` was never called. Now `PlayerController::pauseOnUnplug` is pushed to Java by `Media3AudioOutput::setPauseOnUnplug` (at core start and on every change), `PlayerBridge.setPauseOnUnplug` stores it in `UnplugSetting` and calls `ExoPlayer.setHandleAudioBecomingNoisy`. Media3's own `AudioBecomingNoisyManager` listens for `ACTION_AUDIO_BECOMING_NOISY`, which the system sends for wired headphones, Bluetooth A2DP/LE audio disconnect and USB audio unplug, only while the player is playing. A noisy pause is reported to the core as before (`PAUSE_BECOMING_NOISY`). Test: `packaging/android/test/UnplugSettingTest.java` (the holder logic); the Media3 call itself and the real unplug need a device (owner list below).

## Other release hygiene found

- The release APK still contains Qt's QML debugger plugins (`libplugins_qmltooling_qmldbg_*.so`), the offscreen platform plugin and the mock text-to-speech plugin. They are inert unless started with debug arguments, but a Play build should not ship them. Not changed here (Qt deployment settings, needs an `android-extra-plugins` / plugin-exclusion pass and a test that the UI still starts).
- A debug `-DABP_DEV_TOKEN=ON` build must never be uploaded: `build-android-release.sh` never sets it.
- Qt's `aab` and `apk` targets cannot run in parallel (shared gradle directory), and when gradle signs the output Qt 6.12's `androiddeployqt` exits 20 after a successful build. The script handles both.

## What still needs the owner

1. Play Console developer account (identity and phone verification, fee) and the app entry; decision on the permanent application id `org.oriel.client` (`docs/mobile/README.md`, open question 3: permanent once published).
2. Create the upload keystore (`signing.md`), keep and back it up; register it in Play App Signing.
3. Tag `v0.2.0` (`docs/releasing.md`), build from the tag, upload the AAB.
4. Host the privacy policy at a public URL with a real contact address (`privacy-policy.md`, one placeholder), and put the contact email in the listing.
5. Fill in the forms: Data safety, content rating, target audience, ads, app access (with a demo server and reviewer account the owner runs), the two foreground service declarations with videos.
6. Take the screenshots (`listing.md` shot list) on a phone and a tablet; decide the final logo (the headphones are still placeholder artwork).
7. Recruit 15 to 20 testers and run the 14 day closed test (`closed-test.md`); add Android Auto as a form factor and wait for the car review (`android-for-cars.md`).
8. On a phone, with the signed release build from the closed track: sleep timer and playback with the screen off, an unplug test with wired and Bluetooth headphones with the setting on and off, themed icon (Android 13+ wallpaper colours on), notification icon, Android Auto on the DHU and in a car. None of this was run on a device here.
9. Decide whether to enable R8 and drop the unused Qt plugins for the first Play build.
