# Continuous integration and releases

This page describes what the workflows do. How a release is made, and which pipeline produces which files, is in [releasing.md](releasing.md); this page does not repeat it.

There are two sets of workflows. `.github/workflows/` run on GitHub-hosted runners: on the public repository they run on every push and pull request and are the CI that contributors see (and the release gate checks that `ci` and `android` are green on the tagged commit). `.forgejo/workflows/` are the maintainer's own pipeline on a private Forgejo instance with self-hosted runners; they are not needed to build or contribute, and a Forgejo instance ignores `.github/workflows/` when `.forgejo/workflows/` exists. No secret is stored in the tree.

## Forgejo workflows

Runners are user-level with the **host executor**: no docker and no node, so there are no `uses:` actions and no artifact upload. Checkout is plain git with the job token, and every step calls a script in `scripts/ci/` (so the YAML stays thin and any step can be run by hand). Nothing needs a secret or a repository variable.

| Runner role | Machine | Used for |
|---|---|---|
| Linux runner | A Linux desktop that is also in daily use: system Qt 6.12, Qt 6.12.1 Android kits in `~/Qt`, JDK 21, Android SDK/NDK. Runner capacity 2. | verify, linux, android, AppImage, signed Android |
| macOS runner | An Apple Silicon Mac with Xcode, Homebrew Qt and qtkeychain for the tests; official Qt 6.12.1 and its own QtKeychain in `~/Qt-ci` for the dmg (`scripts/ci/install-qt-macos.sh`); run as a launchd agent (`ProcessType` Interactive). | macOS build and test, dmg |
| Windows runner | A shared Windows PC that is only used on request. | Windows, manual runs only |

The workflow files name the runners by their labels; replace the labels with yours to reuse them.

Every job keeps a copy of its output on the machine, `~/.cache/oriel-ci/logs/<step>-<time>.log` (newest 20), because Forgejo job logs are not reachable through the API (`scripts/ci/logged.sh`).

Builds on the Linux runner run under `nice -n 19` (and `ionice -c3`) with `-j4`.

### `ci.yml` (push to `master`, pull requests, manual)

| Job | Runs on | What it does |
|---|---|---|
| `verify` | Linux runner | `scripts/ci/verify.sh`: shell syntax of every tracked `*.sh`, workflow YAML parses, a11y lint, an SPDX header report and a CHANGELOG report (the two reports never fail). |
| `linux` | Linux runner | `scripts/ci/build-test.sh`: CMake + Ninja Debug with tests against the system Qt (6.12), `ctest -j2` (isolated XDG dirs), then `mockups/tests/run.sh` (a11y lint and one `qmltestrunner` per suite with its own `XDG_CONFIG_HOME`), all offscreen with the software scene graph. |
| `android` | Linux runner | `scripts/ci/android-check.sh`: the Java unit tests (`packaging/android/test/run.sh`) and an arm64 debug APK build. Nothing is uploaded; the job checks that it builds. |
| `macos` | macOS runner | The same `build-test.sh` with Homebrew Qt (see Known flakes). Skipped on pushes to branches other than `master`; it runs on `master`, on pull requests and on a manual run. |

`concurrency` (group `oriel-ci-<ref>`) cancels a run that a newer push to the same ref supersedes. Branch pushes do not start `ci`; open a pull request or use Actions, `ci`, Run workflow on the branch.

**No linux-arm64 job.** GitHub ran an arm64 Linux build on `ubuntu-24.04-arm`; no Forgejo runner has that architecture, so it is dropped on Forgejo.

#### macOS runner QoS (fixed: the `macos` job blocks again)

The Mac's runner is a launchd agent (`~/Library/LaunchAgents/org.forgejo.runner.plist`) with `ProcessType` = `Background` (later `Standard`) and `Nice` 10. Neither `Background` nor `Standard` is enough: macOS runs everything such a launchd job starts at a lowered QoS, so timers fire late and I/O is throttled. The build is fine, but timing-sensitive tests fail or crawl in a job (`api_audio_sync`, `reader_ui_page`, `core_host`, `remote_contract` fail; `api_session` takes 25 s instead of 2.5 s). The same test binaries pass over ssh and when started through `launchctl submit` (standard class), and `taskpolicy -B` from inside the job does not lift it, so it is the plist. Measured on the Mac mini (same binaries, `reader_ui_page` + `remote_contract`, run as launchd agents): `Standard` + `Nice` 10 fails 11 of 15 runs (`realViewScrollsAndAnswersKeys` viewStart 55 vs 88, `positionIsPushedOnlyWhileVisible` pushed 1), `Standard` without Nice 8 of 12, `Interactive` 12 of 12 and `Interactive` + `Nice` 10 12 of 12. So `Nice` is harmless; `ProcessType` must be `Interactive`. The fix is applied on the Mac by the maintainer (it also changes how the runner treats other repositories, which is why CI does not do it):

    sed -i '' 's|<key>ProcessType</key><string>Standard</string>|<key>ProcessType</key><string>Interactive</string>|' ~/Library/LaunchAgents/org.forgejo.runner.plist
    launchctl bootout gui/$(id -u)/org.forgejo.runner && launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/org.forgejo.runner.plist

The runner plist now has `ProcessType` `Interactive`, a run was green, and the `macos` job no longer has `continue-on-error`. The `macos dmg` release job is not timing-sensitive and is unaffected.

### AWS pool (`aws` label, manual runs)

`ci.yml` also has `linux-aws` and `android-aws`: the same scripts as `linux` and `android`, on the `aws` runner pool (a fresh 32-vCPU c7i.8xlarge per job, about two minutes to start, reused for ten minutes, at most two boxes). They run only on a manual run of `ci` (`workflow_dispatch`); `verify`, `macos` and the orion jobs are unchanged and stay the fallback. The pool's runner is root with the host executor on a prebuilt image and `HOME=/root`, so each step first sources `scripts/ci/aws-env.sh`, which sets `HOME`, `PATH`, the Qt prefix, `QMLTESTRUNNER`, `QT_ROOT`, `ANDROID_SDK_ROOT`, `CI_JOBS=32`, `CI_NICE=0` and the S3 cache environment. The scripts fall back to an installed JDK and NDK when the lab machine's paths are missing. Release and signing workflows never run on this pool, and no key is stored there.

### `release.yml` (tags `v*`, manual dry run)

1. `verify tag`: `scripts/ci/check-tag-version.sh`: the tag is `vX.Y.Z[-pre]`, X.Y.Z equals `project(oriel VERSION ...)`, `CHANGELOG.md` has a `## X.Y.Z` section and `[Unreleased]` is empty (the release fails otherwise, so write the notes in the version bump commit).
2. `test gate`: `scripts/ci/build-test.sh` on the Linux runner. Nothing is built or published if it fails.
3. `draft release` (tag pushes only): a **draft** Forgejo release "Oriel X.Y.Z" with the CHANGELOG section as notes (a tag with a suffix is a pre-release). Created with `github.token`, no extra secret.
4. In parallel, each uploading its files straight to the draft: `linux appimage` (Linux runner, `scripts/ci/appimage.sh`), `android apk and aab` (Linux runner, `scripts/ci/android-release.sh`), `macos dmg` (macOS runner, `scripts/ci/dmg.sh`, ad-hoc signed, file name ends `-unsigned.dmg`).

   The AppImage must be built against Qt's official binaries: the distro Qt on the Linux runner links a GPL FFmpeg and `packaging/check-ffmpeg-license.sh` (rightly) refuses it. `scripts/ci/install-qt-linux.sh` installs Qt 6.12.1 with `qtmultimedia qtwebsockets qtimageformats qtspeech qtshadertools` through an aqtinstall venv into `~/Qt-ci` (about 1 GB, once, separate from the Android kits in `~/Qt`) and builds QtKeychain against it. It also sets `NO_STRIP=1` (linuxdeploy's bundled `strip` cannot read the `.relr.dyn` sections of a current Arch) and must not set `LD_LIBRARY_PATH` (it breaks the AppImage helper binaries on a machine with AppImageLauncher). `packaging/linux/build-appimage.sh` therefore points the run path of `usr/bin/oriel` at the official Qt kit and QtKeychain (patchelf) before linuxdeploy runs, so `ldd` cannot resolve a distribution Qt in `/usr/lib` first, and `packaging/linux/check-appimage.sh` fails the build when (1) a bundled `libQt6*.so` differs from the kit copy (ignoring the run path), (2) any bundled ELF file needs glibc newer than 2.34 (the build host is newer than that, so `build-appimage.sh` first removes the host libraries that did not come from the Qt kit or QtKeychain and need a newer glibc, and whatever links to them: glib, libva, PulseAudio, krb5, OpenSSL 4 and the like are left to the user's system; the offscreen Qt platform plugin is bundled for the start-up check), or (3) the packed AppImage does not stay up for 10 s under `QT_QPA_PLATFORM=offscreen` or does not log its `Oriel <version>` header (the app has no `--version` flag). The release tools are pinned by release tag and SHA-256 in `build-appimage.sh` (linuxdeploy `1-alpha-20251107-1`, its Qt plugin `1-alpha-20250213-1`, the AppImage runtime `type2-runtime 20251108` passed through `LDAI_RUNTIME_FILE`), QtKeychain by commit (`build-qtkeychain.sh`) and aqtinstall by version (`install-qt-linux.sh`, 3.3.0). To update a pin, change tag and hash together in one commit.

   Android: `packaging/android/check-apk.sh` runs after every APK build (`android-release.sh`, `android-check.sh`, and the GitHub `android` and `release` jobs). It reads `aapt2 dump badging` (package `org.oriel.client`, `versionCode` = major*10000 + minor*100 + patch, `versionName`, `minSdkVersion` 28, native code arm64-v8a only), requires the app library, Qt's Android platform plugin and `libssl_3.so`/`libcrypto_3.so` in the APK and runs `apksigner verify --print-certs`; `EXPECT_CERT_SHA256` turns the printed signer fingerprint into a check.
   macOS: the dmg is built against Qt's official macOS binaries (`scripts/ci/install-qt-macos.sh`: aqtinstall 3.3.0, Qt 6.12.1 `clang_64` plus the Linux module list, into `~/Qt-ci`, and QtKeychain from the pinned commit built with the same deployment target). Their `minos` is 14.4, so the preset, `Info.plist.in` and `LSMinimumSystemVersion` say 14.4 and that is true. `packaging/macos/build-dmg.sh` runs `vtool -show-build` over every Mach-O file of the bundle and fails (`STRICT_MINOS=1` is the default) when one needs a newer macOS than `LSMinimumSystemVersion`; a Homebrew build needs `STRICT_MINOS=0`, which raises the declared minimum instead (Homebrew bottles carry the minos of the macOS they were poured on, 26 to 27 on the Mac runner). The app pins Qt's darwin (AVFoundation) media backend and the script drops the FFmpeg plugin that official Qt adds, and Qt's sql driver plugins. `packaging/macos/check-dmg.sh` then mounts the packed dmg, runs `codesign --verify --deep --strict`, repeats the minos and Homebrew-link check on the mounted bundle and starts the bundled binary for 8 s under `QT_QPA_PLATFORM=offscreen` (the offscreen plugin is added to a copy), requiring a clean log and the `Oriel <version>` header. It needs no window server and always runs; `SKIP_SMOKE=1` only skips the real-window `smoke-test.sh`. All three packaging scripts pass `-DORIEL_RELEASE=ON` when given a version, so a shallow checkout by SHA (no tag) still builds `X.Y.Z` without the `+<hash>` build id.

5. `checksums`: `SHA256SUMS.txt` over every uploaded asset. The owner reviews the draft and publishes it ([releasing.md](releasing.md)).

Android signing is decided on the host: when `~/.oriel/keystore.properties` exists on the Linux runner (see [play/signing.md](play/signing.md)) the APK and AAB are signed with the upload key and named `oriel-X.Y.Z-android-arm64.apk` and `oriel-X.Y.Z-android.aab`; otherwise they get a throw-away key and `...-debug-signed...` names (not for Play) and the job log says so. The keystore is read from the host by Gradle and is never copied, printed or uploaded.

**Windows** is never part of a Forgejo tag run. Manual run only: Actions, `release`, Run workflow, tick `windows`. It runs on the Windows runner, a shared PC: start it only when its owner agrees. It builds the installer and portable zip and prints their checksums (the files stay in `dist/` on the machine, so the Forgejo release has no Windows files; the GitHub release does, see [releasing.md](releasing.md)). The Windows packaging has been built in CI but never started on a desktop ([build-windows.md](build-windows.md)). Optional repository variable `WINDOWS_QT_ROOT` points at the Qt kit.

**Android TLS:** the APK ships OpenSSL 3.5 (supported until April 2030), built by `scripts/ci/build-android-openssl.sh` from the official tarball whose SHA-256 is pinned in the script (the KDAB prebuilts are 3.1.8, out of support). `android-release.sh` builds it once into `~/Android/openssl-3.5` on the host (needs patchelf). Review this pin at every release: change `OPENSSL_VERSION` and `OPENSSL_SHA256` together.

**Windows package:** the installer's uninstaller deletes only the files the installer put there (list generated by `build-windows.ps1`), the installer refuses a non-empty folder that is not an earlier Oriel install, and the Visual C++ runtime DLLs are copied next to `oriel.exe` (not the `vc_redist` installer). Not run on a Windows desktop.

**Dry run (Forgejo):** Actions, `release`, Run workflow (optionally set `tag`). A manual run is always a dry run (GitHub: `release.yml` has no `dry_run` input any more, the release job needs a tag push); only a tag push releases. Tag and input values reach the shell only through `env:`. A re-run of a tag deletes the stale GitHub draft of that tag before creating the new one (published releases are never touched); the Forgejo script reuses an existing draft. It runs the whole pipeline except the release and uploads: the files stay in `dist/` of each job workspace and their SHA-256 sums are printed in the log.

Forgejo job logs are not reachable through the API. When a job fails, reproduce it by hand the way it runs: a fresh `git clone` of the branch on the machine (on the Mac for the macOS jobs) and the same `scripts/ci/...` command.

### Running the steps by hand

    scripts/ci/verify.sh
    scripts/ci/build-test.sh build/ci          # Linux or macOS, nice -n 19, -j4 (CI_JOBS, CI_NICE=0 to change)
    scripts/ci/android-check.sh build/android  # Java tests and the debug APK
    scripts/ci/android-release.sh 0.2.0        # release APK/AAB into dist/
    scripts/ci/check-tag-version.sh v0.2.0
    scripts/release-notes.sh 0.2.0

Known gaps on Forgejo: no arm64 Linux, no macOS smoke test (`SKIP_SMOKE=1`, it needs a window server), no notarization, no branch protection configured.

# GitHub Actions

What follows describes `.github/workflows/`. They run on GitHub-hosted runners (on a private repository only while GitHub billing allows it; on a public one always). The numbers in it were measured on GitHub-hosted runners in December 2026.

## Workflows

| Workflow | Runs on | What it does |
|---|---|---|
| `ci.yml` | push to `master`, every pull request, manual | Linux x64 and arm64 (`ubuntu-latest`, `ubuntu-24.04-arm`) and macOS: build with Ninja and ccache, `ctest --output-on-failure`, `bash mockups/tests/run.sh` (a11y lint and the QML suites). Test logs are uploaded on failure. macOS runs on pull requests only when `src/ qml/ tests/ third_party/ cmake/ mockups/`, `CMakeLists.txt`, `CMakePresets.json` or `ci.yml` changed; always on `master`. |
| `ci.yml` job `ios-simulator` | same triggers as macOS (also when `packaging/ios/` or `scripts/ios/` changed) | Builds the iOS Simulator app (arm64, Release, Xcode generator) with `scripts/ios/build-sim.sh`, using Qt for iOS fetched from download.qt.io by `scripts/ios/fetch-qt-ios.py` (cached) and the macOS kit as host tools, then checks the bundle id and that the binary is an arm64 simulator build. Tests are not cross-built. Nothing is uploaded or released. |
| `release.yml` job `ios testflight` | tag pushes only, after `verify tag` and `ci passed`; `continue-on-error`, not needed by `draft release` | Builds the device app (Xcode archive, Release, cloud-managed signing), exports an App Store `.ipa` and uploads it to TestFlight with `scripts/ci/ios-testflight.sh`. Skipped (green, steps skipped) unless `APPLE_TEAM_ID`, `APPLE_API_KEY_P8_BASE64`, `APPLE_API_KEY_ID` and `APPLE_API_ISSUER_ID` are all set. A failure never blocks the release. See `docs/ios/build-ios.md`. |
| `android.yml` | push to `master`, tags `v*.*.*`, pull requests touching Android, `src/`, `qml/` or CMake files, manual | Java unit tests (`packaging/android/test/run.sh`) and the arm64 debug APK (artifact `oriel-android-arm64-debug-apk`, kept 14 days). |
| `windows.yml` | push to `master`, pull requests touching `src/`, CMake or `packaging/windows/`, manual | Windows x64 build, ctest, portable zip and installer. `continue-on-error: true`: it reports and never blocks. Findings: [build-windows.md](build-windows.md). |
| `release.yml` | tags `v*.*.*`, manual (`dry_run`) | See below. |

Qt is 6.12.1 everywhere except Windows (6.10.3: aqtinstall 3.3.0 cannot list Qt 6.11+ for Windows). Linux and Android use `jurplel/install-qt-action` with the modules `qtmultimedia qtwebsockets qtimageformats qtspeech` (Android also builds a host `gcc_64` Qt). macOS uses `install-qt-action` too (official binaries, same version; the dmg is built from them). QtKeychain is built from source against the installed Qt by `scripts/ci/build-qtkeychain.sh` (a distro package would link a different Qt) and cached.

Tests that need a network or a live server are opt-in already and are not enabled in CI. Tests run with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software`.

## Release (`release.yml`)

1. The owner tags ([releasing.md](releasing.md) has the full procedure): `git tag -a vX.Y.Z -m "Oriel X.Y.Z" && git push origin vX.Y.Z` ([releasing.md](releasing.md)). Nothing else creates tags.
2. `verify` runs `scripts/ci/check-tag-version.sh`: the tag must be `vX.Y.Z[-pre]`, X.Y.Z must equal `project(oriel VERSION ...)` in `CMakeLists.txt`, and `CHANGELOG.md` must have notes for it (`scripts/release-notes.sh`).
3. Builds: Linux AppImage (`packaging/linux/build-appimage.sh`), macOS dmg, Android release APK and AAB, Windows zip and installer (experimental, may be missing).
4. A draft GitHub Release is created with the changelog section as notes and `SHA256SUMS.txt`. The owner reviews and publishes it. A tag with a suffix (`v0.3.0-beta.1`) becomes a draft pre-release.

Files are labelled by what they are:
- macOS dmg: `...-unsigned.dmg`. Ad-hoc signed only, not notarized. The owner signs and notarizes locally (`MACOS_SIGN_IDENTITY`, see [build-macos.md](build-macos.md)) and replaces the asset.
- Android: `...-debug-signed.apk/.aab` unless the keystore secrets below exist (then the names carry no suffix). A debug-signed AAB cannot go to Play.

Dry run: Actions, release, Run workflow, keep `dry_run` ticked (optionally set `tag`). It runs every build and uploads the artifacts to the run page, and creates no release. The `release` job only runs for a real tag push.

### Secrets (set by the owner, none are created by CI)

Repository settings, Secrets and variables, Actions. Optional, for an upload-signed Android release:

| Secret | Content |
|---|---|
| `ORIEL_KEYSTORE_BASE64` | `base64 -w0 upload.jks` |
| `ORIEL_KEYSTORE_PASSWORD` | keystore password |
| `ORIEL_KEY_ALIAS` | key alias |
| `ORIEL_KEY_PASSWORD` | key password |

The four values are visible only to the two steps that need them (`Signing key`, `Build release APK and AAB`) and only on a tag push; pull requests and manual runs always get the throw-away key. For stronger isolation put them in a GitHub environment that only tag runs may use.

How to make the keystore: [play/signing.md](play/signing.md). Without them the build still succeeds and says so in a notice. The release job needs only the automatic `GITHUB_TOKEN`; no PAT.

## Security and hygiene

- Every workflow sets `permissions: contents: read`; only the release job gets `contents: write`.
- Actions are pinned to a commit SHA (the tag is in a comment next to it). Dependabot (monthly, one grouped PR for all actions) proposes updates; review the pins when a release is prepared, they are older than the current action releases.
- `.github/CODEOWNERS` makes `@shatteredeagle` the reviewer of everything.
- `concurrency` cancels a superseded run of the same ref (not for release).

## Caching and cost

- Qt: `install-qt-action` cache. Compiler: `ccache` through `hendrikmuhs/ccache-action` (500 MB per job). QtKeychain: `actions/cache`. Gradle downloads on every Android run.
- Measured on the first green runs (2026-12-21, warm Qt cache, cold-to-warm ccache): `linux-x64` 5.5 min, `linux-arm64` 6 min, `macos` 6.5 min (billed about 65 min at 10x), `android` apk 4.5 to 8 min, java tests 0.5 min, `release.yml` dry run 11 to 12 min wall for all four platforms (macOS 4 min, Windows 10 min, AppImage 11 min, Android 11 min), `windows.yml` 25 to 40 min (MSVC without a compiler cache, see build-windows.md; billed 2x). A pull request that only touches docs runs the Linux jobs (cheap) and skips macOS.
- If cost matters more, set `macos` to `workflow_dispatch` only or drop `ubuntu-24.04-arm`.

## Running things locally

`act` is not needed. The workflows only call scripts that run on a dev machine:

    cmake -S . -B build/ci -G Ninja -DCMAKE_BUILD_TYPE=Release -DABP_BUILD_TESTS=ON && cmake --build build/ci
    QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software ctest --test-dir build/ci --output-on-failure
    bash mockups/tests/run.sh            # QMLTESTRUNNER=/path/to/qmltestrunner if it is not in /usr/lib/qt6/bin
    sh packaging/android/test/run.sh     # Java tests
    scripts/ci/check-tag-version.sh v0.2.0
    scripts/release-notes.sh 0.2.0

Android, AppImage and dmg packaging: [build-android.md](build-android.md), `packaging/linux/build-appimage.sh`, `packaging/macos/build-dmg.sh`. Heavy builds are best run on a machine with enough cores; nothing here depends on one.

## Branch protection (suggested, not enabled)

Require the Linux jobs (and macOS when it ran) before merge on `master`:

    gh api -X PUT repos/shatteredeagle/oriel/branches/master/protection --input - <<'EOF'
    {
      "required_status_checks": { "strict": false, "contexts": ["linux-x64", "linux-arm64"] },
      "enforce_admins": false,
      "required_pull_request_reviews": { "required_approving_review_count": 0, "require_code_owner_reviews": false },
      "restrictions": null,
      "allow_force_pushes": false,
      "allow_deletions": false
    }
    EOF

Do not list `macos` as required: it is skipped on pull requests that touch no native code, and a skipped required check blocks the merge on some setups. `android` and `windows` are not required (Windows is allowed to fail). Private-repo branch protection needs a paid GitHub plan; if the call returns 403, the plan does not allow it.

## Known flakes and gaps

- **`downloads_manager` / `cancelDeletesEverything` flake: fixed.** It was the test fixture `MockHttp` freeing its connection table before its child sockets (heap use-after-free in `~MockHttp`), fixed in `tests/downloads/mock_http.h` and covered by `mockServerTeardownWithLiveConnections`. No retry is needed for it any more.
- macOS `ctest` retries only `remote_contract` (`--repeat until-pass:3`): `listeningMovesLastUpdate` failed once on the hosted runner (a book not yet present) and is not understood. A retry shows as `Test Passed` after a `Failed` line in the log: if it starts needing the third attempt, look at it. `downloads_manager` no longer retries: its intermittent SIGABRT/SIGSEGV was the test fixture `MockHttp` freeing its connection table before its child sockets (heap use-after-free in `~MockHttp`), fixed in `tests/downloads/mock_http.h` and covered by `mockServerTeardownWithLiveConnections`.
- `tests/remote` `positionIsPushedOnlyWhileVisible` compared a throttled push for exact equality; it now allows one throttle window of lag.
- `release.yml` also runs (as a dry run, no release) on a pull request that changes it or `scripts/ci/`, so a change to the release path is tested before a tag needs it. The macOS smoke test (`packaging/macos/smoke-test.sh`, needs a window server) is skipped there (`SKIP_SMOKE=1`); run `packaging/macos/build-dmg.sh` locally before a real release.
- Aqtinstall cannot install Qt 6.11+ for Windows yet, so Windows is on Qt 6.10.3 ([build-windows.md](build-windows.md)).
