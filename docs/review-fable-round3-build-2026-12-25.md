# Oriel review, round 3: build, tests, CI and release, repository hygiene, 2026-12-25

Reviewed: `~/code/oriel` at `df43502` (the tip of `origin/master` when the review started; it moved to `93918a2` during the review, four commits that change a paragraph of `docs/ci.md`, a comment in `scripts/ci/build-test.sh` and iOS development hooks, none of which touches a finding below). Lens: CMake and packaging, the Forgejo and GitHub workflows, licensing, test quality, documentation accuracy, the 0.2.0 changelog, and what the tree and its history would show if the repository were public. Application logic is out of scope here.

What was done besides reading:

- A full build with tests in a scratch build directory on the Linux runner host (`scripts/ci/build-test.sh`, system Qt 6.12.1, Debug) while the host had a load average near 60. Result: 55 of 55 `ctest` entries passed, the 13 QML suites passed (318 test functions), the a11y lint reported nothing.
- Three more `ctest -j8` rounds on that build: two clean, one failure (R3B-22). 150 runs of the failing function, 40 runs of the `remote_contract` function that has a retry in the GitHub workflow.
- A second build of 13 test binaries with AddressSanitizer and UBSan (the reader's zip, XML and layout tests, downloads, the API client, gateway and session tests, the core and the IPC contract test; leak detection off). No sanitizer report. One wall-clock assertion failed in that slow build (R3B-21).
- A small CMake project to confirm how `ctest` treats `PASS_REGULAR_EXPRESSION` together with a failing exit code (R3B-10).
- Read-only queries against GitHub: repository settings, remote refs, pull requests, Actions runs and their logs, and the commit each pinned action tag points at.
- Public sources read for single facts: linuxdeploy's `src/core/appdir.cpp` (R3B-2), the upstream files of the two vendored libraries (section 4), the OpenSSL support dates (R3B-6).
- The job logs that `scripts/ci/logged.sh` keeps on the Linux runner (`~/.cache/oriel-ci/logs/`), in particular the release dry run of 2026-12-25 01:22.
- `objdump -T` on the Qt libraries of the Linux runner, and `vtool -show-build` on the Homebrew libraries of the Mac runner (read-only).
- `git log -p` of `origin/master` searched for host names, addresses, mail addresses, keys, tokens and identifiers; every image blob that ever was in the history (126 that are no longer in the tree, 245 that are) looked at as contact sheets.

Not done: nothing was built on macOS or Windows, no package was installed or started, no emulator was run, the gateway repository was not read.

Severity: high = settle before the repository is made public or before a tag is pushed; med = fix before the first public release; low = polish or hardening. Confidence says how sure the stated facts are, not how likely a consequence is; consequences that were not observed are marked as such.

## 1. Earlier findings touched by this review

| ID | Verdict | Notes |
|---|---|---|
| B1 (action pinning) | Correct | All eight pinned SHAs in `.github/workflows/*.yml` were compared with the commit their tag points at through the GitHub API; all match (round 2 could not check this offline). The pins are old (checkout v4.2.2 against v7.0.1, cache v4.2.0 against v6.1.0, upload-artifact v4.6.0 against v7.0.2); the Dependabot pull request that would have moved them was closed, not merged. `docs/ci.md:116` still says the actions are pinned by tag. |
| B1 / R2-28 (release gate) | Correct | `linux`, `macos` and `android` in `.github/workflows/release.yml` now need `ci-gate` (`:86-88`, `:122-124`, `:148-150`), and the gate asks for a green `ci.yml` and `android.yml` run (`:73`). Remaining gaps are new findings R3B-7, R3B-9 and R3B-13. |
| R2-28 (stale sentences) | Correct | `README.md:86` and `docs/known-gaps.md:21` are right now. `SECURITY.md:34` still says the desktop form does not warn about plain http (R3B-19). |
| R1 (changelog) | Partial again | The round-1 fixes are in `[0.2.0]`. None of the round-2 fixes is, and `[Unreleased]` again holds entries that are in the tree (R3B-15). |
| T1 (fixed waits) | Partial | `docs/testing.md:3-8` counts 82 fixed waits at `de20749`; the command it gives prints 93 at `df43502`. 28 `QSKIP`s, as documented. |
| T1 (C2 test) | Weak | `tests/app/tst_core.cpp:293-318` says in its own comment that it passes with the old 30 s stale time as well. It guards the outcome, not the fix. |
| L1 | Correct | `LICENSES/Apache-2.0.txt` and `LICENSES/BSD-2-Clause-micro-ecc.txt` exist, are installed into the AppDir (runner log) and compiled into the app (`CMakeLists.txt:174-176`). |
| M1 | Correct | No `/tmp/oriel-wt-S1` path and no `run-spike.sh` reference is left under `tools/`. |
| `downloads_manager` flake | Correct, as far as it can be shown | The runner logs show the failure twice in nine runs before `0166e51` (heap corruption, then the stack-trace handler hung until the 300 s timeout) and one green run after it. In this review the test passed five more times, once in an AddressSanitizer build with no report, which would have caught a remaining use-after-free. |

## 2. New findings

| ID | Sev | Conf | Area | Short form |
|---|---|---|---|---|
| R3B-1 | high | high | Going public | The pre-scrub history is still served by the GitHub remote through pull-request refs, and the Actions history points at it |
| R3B-2 | high | high (facts), med (effect) | Linux package | The AppImage from the primary pipeline bundles the build host's Qt and about 80 host libraries, not the official Qt it was compiled against |
| R3B-3 | med | high | Going public | The scrubbed history itself still holds a screenshot of a real library and a log with home paths |
| R3B-4 | med | high | macOS package | The dmg declares macOS 13 as minimum; the bundled Homebrew libraries need macOS 27 |
| R3B-5 | med | high | Android release | The first public APK would be signed with a per-build throw-away key; the file name does not prove the signature |
| R3B-6 | med | high | Android release | The APK ships OpenSSL 3.1.8, a branch that is out of support since March 2025; the pin is a 7-character commit of prebuilt binaries |
| R3B-7 | med | high | Release gate | No packaged artifact is ever started; the only blocking test platform is Linux x86_64 |
| R3B-8 | med | high | Release process | Two release pipelines and three written procedures; nothing says which files are the release |
| R3B-9 | med | high | Supply chain | Release tools are fetched unpinned and unverified; the signing variables are visible to every step of the job |
| R3B-10 | low | high | Tests | `tst_android_java_logic` passes when only the first of its ten suites passes |
| R3B-11 | low | high | Tests | The tests of the real audio path are skipped on every hosted runner and count as passed; a playback that never starts is also a skip |
| R3B-12 | low | high | Release | AppImage and dmg from the Forgejo release carry a development build id |
| R3B-13 | low | med | GitHub release | A failed Windows job is not reported the way the workflow intends; a re-run makes a second draft |
| R3B-14 | low | high | Workflows | Tag name and inputs are pasted into shell text; pull requests run on host-executor runners |
| R3B-15 | low | high | Changelog | 0.2.0 is not ready to tag, and the tag check cannot tell |
| R3B-16 | low | high | Licensing | The notices do not match what the packages carry in several places |
| R3B-17 | low | high (mechanism), low (effect) | Windows package | Uninstall deletes the whole chosen folder; the C++ runtime is shipped as an installer that nothing runs |
| R3B-18 | low | med | Build | The documented minimum Qt (6.5) and CMake (3.21) are not what the tree needs |
| R3B-19 | low | high | Docs | Stale or contradicting statements, by file and line |
| R3B-20 | low | high | Hygiene | Internal details in tracked files, missing `.gitattributes`, SPDX gaps, repository settings |
| R3B-21 | low | high | Tests | Smaller test-quality items: a test that opens the real user settings, no sanitizer or lint job, the `remote_contract` retry |
| R3B-22 | low | high | Tests | A new flake, reproduced: `api_extras` fails about once in 75 runs under load because the clock-skew estimate includes latency |

### R3B-1 (high): the pre-scrub history is still reachable on the GitHub remote

Facts, all checked on 2026-12-25 with the repository still private:

- `git ls-remote origin` lists `refs/heads/master` and `refs/pull/1/head` to `refs/pull/6/head`. Pull-request refs cannot be deleted by pushing; they keep their commits alive on the server.
- The heads of pull requests 3 and 5 are in the local clone (`ebed79e`, `e018b13`). `git log --format=%ae a7349aa..e018b13` prints the owner's personal mail address for all 140 commits, and the tree at `e018b13` still has the private domain in `docs/ios/PLAN.md` and `docs/ios/build-ios.md`.
- The heads of pull requests 4 and 6 are not local. The GitHub compare API reports a pre-scrub commit of 2026-12-24 as an ancestor of both, `compare/master...<head of 6>` says "diverged", 173 commits not on `master`, merge base `a7349aa`, and the contents API still returns the internal handoff note at that head. So everything the scrub removed (author address, private domain, handoff note) is one `git fetch origin refs/pull/6/head` away.
- `gh run list` shows Actions runs for pre-scrub commits. Making a private repository public makes its Actions history, logs and unexpired artifacts public as well, and each run links its commit. A commit page with `.patch` appended prints the author address.

Effect: flipping this repository to public publishes what the scrub was meant to remove.

Fix: do not change the visibility of this repository. Create a new one and push only the cleaned `master` (after R3B-3), then set description, topics and security settings there; keep the old one private or delete it. The alternative is asking GitHub Support to remove the pull-request refs and run garbage collection, and deleting every workflow run first. In the local clone, the remote-tracking branches `origin/ci/*` and `origin/dependabot/*`, `forgejo/ci/forgejo`, `refs/original/*`, `ebook-reader` and one old worktree branch still hold pre-scrub commits: never `git push --all` or `--mirror` from it to a public remote.

### R3B-2 (high): the AppImage from the primary pipeline bundles the host's Qt

Evidence:

- `packaging/linux/build-appimage.sh:17` installs the binary into the AppDir. `qt_standard_project_setup` (`CMakeLists.txt:55`) gives the installed binary the run path `$ORIGIN:$ORIGIN/../lib` (checked with `readelf -d` on a local install), and `AppDir/usr/lib` is empty at that moment, so `ldd` falls back to the system directories. `scripts/ci/install-qt-linux.sh:22-25` sets `CMAKE_PREFIX_PATH` and `PATH` only and says on purpose that `LD_LIBRARY_PATH` is not set.
- `build-appimage.sh:38` then runs linuxdeploy. Its first pass deploys the dependencies of `usr/bin/oriel` as `ldd` resolves them. The runner log of the release dry run (`appimage-20261225-012206.log`, a build against the official Qt in `~/Qt-ci`) shows at lines 427-447 and 475 `Deploying shared library /usr/lib/libQt6Core.so.6` and the same for `libQt6Gui`, `libQt6Network`, `libQt6Qml`, `libQt6Quick`, `libQt6QuickControls2`, `libQt6QuickTemplates2`, `libQt6Multimedia`, `libQt6WebSockets`, `libQt6TextToSpeech`, `libQt6DBus`, `libQt6OpenGL`, `libQt6QmlMeta`, `libQt6QmlModels`, `libQt6QmlWorkerScript` and `/usr/lib/libqt6keychain.so.1`; lines 523-526 and 585 copy them into `AppDir/usr/lib`.
- The Qt plugin later announces `Copying file ~/Qt-ci/6.12.1/gcc_64/lib/libQt6Core.so.6 to AppDir/usr/lib/libQt6Core.so.6` (line 5207 and following). linuxdeploy prints that line before it checks the target: `copyFile` in its `src/core/appdir.cpp` returns early with a debug-level "File exists, skipping" when the target exists and `overwrite` is false, which is the default used for deferred copies. The system copies stay.
- The same first pass pulls the dependency closure of the distribution's Qt into the bundle: 99 distinct `/usr/lib` files in the log, among them ICU 78, `libssl.so.4` and `libcrypto.so.4`, libcurl with nghttp2, nghttp3, ngtcp2, libssh2 and Kerberos, libproxy with duktape, glib, libsystemd, PulseAudio with libsndfile, FLAC, Vorbis, Opus, mpg123 and LAME.
- Measured on the runner: the distribution's `libQt6Gui.so.6`, `libQt6Multimedia.so.6` and `libcurl.so.4` need `GLIBC_2.43`, ICU and OpenSSL need `GLIBC_2.38`; the official Qt 6.12.1 libraries need `GLIBC_2.34`, and a locally built `oriel` binary needs `GLIBC_2.34` and `GLIBCXX_3.4.30`. The distribution's QtKeychain is 0.18.0; the one the script builds for the package is 0.15.0 and is not the one bundled.
- `packaging/check-ffmpeg-license.sh` still passes ("5 libav* file(s) inspected") because the media plugin and its FFmpeg come from the official Qt. The check looks at file names of FFmpeg only.

Effect: the Linux file of a Forgejo release mixes the distribution's Qt libraries with the official Qt's plugins and QML modules, needs glibc 2.43 or newer (not observed: it should fail to start on Ubuntu 24.04, Debian 13, Fedora 42 and older with a `GLIBC_2.43 not found` error, and start on the build machine, so the owner's own try would not show it), and carries about 80 host libraries, most of which the notices do not name (curl, OpenSSL 4, Kerberos, libssh2, glib, libsystemd, PulseAudio, libsndfile, LAME, mpg123 and others; `THIRD-PARTY-NOTICES.md:36` covers only what Qt itself bundles). `docs/ci.md:48`, `docs/licensing.md:97-99` and `THIRD-PARTY-NOTICES.md:99-105` all describe official Qt binaries. The GitHub job should not be affected in the same way (not verified): `install-qt-action` exports `LD_LIBRARY_PATH` for the Qt it installed, the workflow appends to it at `.github/workflows/release.yml:112`, and the hosted image is not expected to have a system Qt 6.

Fix: build the AppImage where no system Qt exists and the C library is old (a container with the oldest distribution to support, official Qt only). Until then make linuxdeploy see the official libraries first (pass them with `--library`, or set the library path for the linuxdeploy call only). Add three checks after the AppDir is populated: every `libQt6*.so.6` in it is byte-identical to the one in the Qt kit, the highest `GLIBC_` version over all bundled files is at or below the target, and the AppImage starts (`QT_QPA_PLATFORM=offscreen`, a few seconds, TLS and multimedia back ends present).

### R3B-3 (med): the scrubbed history still holds a real-library screenshot and a log with home paths

- `docs/mobile/a0-shot-emulator-library.png` (754,834 bytes) was added in `466387b` and removed in `4816d67` ("Pre-push audit: drop tracked log and real-library screenshot"). It is still in the history of `origin/master`: `git show 4816d67^:docs/mobile/a0-shot-emulator-library.png`. It shows four titles of the owner's library with their commercial cover art.
- `aqtinstall.log`, same two commits: 172 of its 252 lines carry the owner's home directory path.
- `.forgejo/workflows/release.yml:173` has the same home path in the current tree.

Nothing else of this kind was found: no key, token, password, real UUID, real host name or mail address in the text history of `origin/master`, and all other images are renders of the public-domain mock library.

Fix: before the history is published, remove the two paths from it (`git filter-repo --invert-paths --path aqtinstall.log --path docs/mobile/a0-shot-emulator-library.png`) or publish a squashed history as was done on 2026-12-17. Replace the path in the workflow with `$HOME` or the lookup that `scripts/ci/build-test.sh:39-44` already has.

### R3B-4 (med): the dmg says macOS 13, the bundled libraries say macOS 27

- `packaging/macos/Info.plist.in:17` sets `LSMinimumSystemVersion` 13.0, `CMakePresets.json:16-17` builds with deployment target 13.0, `docs/build-macos.md:27` and `:33` repeat it.
- `packaging/macos/build-dmg.sh:13-14` and `:29` bundle Homebrew's Qt with `macdeployqt`. Homebrew builds its bottles for the macOS release they are poured on. Measured on the Mac runner (macOS 27.0.1, Homebrew Qt 6.12.1): `minos` is 27.0 for QtQml, QtMultimedia, QtWebSockets, QtTextToSpeech, pcre2, zstd and ICU, 27.2 for QtKeychain, 26.0 for OpenSSL, 14.4 for QtCore, QtGui and QtNetwork.
- `.github/workflows/release.yml:129` and `ci.yml:130` run `brew install qt` with no version, so the GitHub dmg carries whatever Qt Homebrew has that day.

Effect (not observed): on macOS 13 to 26 Finder lets the app start and it then fails in the loader or at the first missing symbol. The source offer in the notices names Qt 6.12.1, which is only true while Homebrew stays there.

Fix: build the dmg against Qt's own macOS binaries (`QT_ROOT` is already supported by the script) and QtKeychain built with the same deployment target, or set the minimum from what is bundled. Let `build-dmg.sh` fail when any bundled Mach-O has a `minos` above `LSMinimumSystemVersion`.

### R3B-5 (med): the first public APK would be signed with a throw-away key

- Without a keystore, `scripts/ci/android-release.sh:20-24` sets `ORIEL_DEBUG_SIGN_AAB=1`, and `scripts/build-android-release.sh:20-26` then makes a new key in the build directory (`-validity 30`, password `throwaway`). The Forgejo workspace is new for every run, so every release gets another key.
- The runner has no keystore today (dry-run log, line 2: "no upload keystore on this host"), and the GitHub repository has no secrets (`gh secret list` is empty). A tag pushed now produces `...-debug-signed.apk` on both pipelines.
- Android refuses to install an update signed with another key. Whoever installs the 0.2.0 APK has to uninstall it for 0.2.1, which deletes downloads, settings and the token vault. The release note text (`.forgejo/workflows/release.yml:127`, `.github/workflows/release.yml:296`) says "for sideloading only" and does not say this.
- The name is derived from whether a properties file or two secrets exist (`android-release.sh:13-14`, `release.yml:199-202`), not from the result. If the key alias is missing, Gradle leaves the output unsigned (`packaging/android/build.gradle:30-31`) and the file is still named `upload-key`.

Fix: create the release key before the first public APK and sign the sideload APK with a stable key from the start. After the build run `apksigner verify --print-certs`, compare the certificate fingerprint with one that is written in the repository, and name or fail the build from that. Say in the release notes which fingerprint to expect.

### R3B-6 (med): the APK ships an OpenSSL branch that is out of support

- `.github/workflows/android.yml:30`, `:91-96` and `release.yml:35`, `:190-195` take `libssl_3.so` and `libcrypto_3.so` from a third-party repository of prebuilt binaries at commit `b71f147`. `THIRD-PARTY-NOTICES.md:35` and `:47-48` name the result: OpenSSL 3.1.8 of 11 February 2025. `docs/mobile/a0-logs/emulator-key-lines.txt:2` shows the same at run time.
- OpenSSL 3.1 reached the end of its support on 2025-03-14 and 3.1.8 was its last release (endoflife.date, read on 2026-12-25; 3.0 ended on 2026-09-07, 3.5 is the long-term branch until April 2030). All TLS of the Android app, including the password at sign-in, goes through this library.
- The pin is a 7-character abbreviation, the two files are not checked against a hash, and Dependabot cannot see the pin, so nothing will ever propose an update.

Fix: move to the 3.5 branch, pin the full commit id and the SHA-256 of both files, and add a line to the release checklist to review this pin.

### R3B-7 (med): nothing starts a package, and only Linux x86_64 blocks

- Forgejo: the release test gate is `scripts/ci/build-test.sh` on the Linux runner (`.forgejo/workflows/release.yml:79-97`). The macOS job of `ci.yml` is `continue-on-error` (`.forgejo/workflows/ci.yml:93`), so a macOS test failure blocks neither `master` nor a release, and the dmg is built on a platform whose tests are advisory. There is no arm64 Linux, Windows is manual, and no workflow on either side compiles the iOS target.
- GitHub: the workflows have not run on the current tree. The last runs that executed were green on 2026-12-24 19:22 UTC, failed in the macOS QML suites at the next push and failed `core_host` on all three platforms at the one after (fixed since by `ed3aef2`, never confirmed on a hosted runner); every run since ended in seconds without steps.
- No job starts what it built. The AppImage has no smoke test at all. The dmg has one (`packaging/macos/smoke-test.sh`) and both pipelines switch it off (`.github/workflows/release.yml:133`, `scripts/ci/dmg.sh:9`). The APK is not installed in an emulator in any workflow (`tools/emulator-smoke` is run by hand). The Windows files have never been started by anyone (`docs/build-windows.md:52`).

R3B-2 and R3B-4 are both the kind of defect that a start on a clean system image finds in a minute.

Fix: add a start test per package on an image that is not the build machine. Fix the Mac runner's launchd setting and remove `continue-on-error`. Wait for one green GitHub run on the public repository before the first tag (the GitHub gate needs it anyway).

### R3B-8 (med): two pipelines, three procedures

- `docs/ci.md:3` calls Forgejo the primary CI and describes its release at `:41-49`. `docs/releasing.md:69-70` says the tag is pushed to `origin` and that `.github/workflows/release.yml` builds the release. `docs/build.md:45-51` describes a release by hand with three scripts.
- A tag pushed to both remotes yields two drafts with files of the same name and different content: different build machines, different Qt for macOS, and a different AppImage (R3B-2). The checksums differ. No document says which draft is published or that the other one must be discarded.
- `README.md:55` promises an installer and a portable zip for Windows on the releases page. The Forgejo release never attaches Windows files: its Windows job is manual and leaves the files on the machine (`.forgejo/workflows/release.yml:242-269`), and `SHA256SUMS.txt` is written at tag time without them.
- `docs/ci.md:3` and `:72` say the GitHub workflows do not run because of billing. On a public repository they run on every push and pull request, and they are the only CI an outside contributor sees.

Fix: decide which pipeline produces the public files and write one procedure. If it is GitHub, the Forgejo release can stay a dry run. If it is Forgejo, add the upload to GitHub and the checksum file to the procedure, and fix R3B-2 first.

### R3B-9 (med): unpinned release inputs, and signing variables visible to the whole job

- `packaging/linux/build-appimage.sh:22-23` downloads linuxdeploy and its Qt plugin from the `continuous` release, on every run, with no hash. The dry-run log shows that appimagetool then downloads the AppImage runtime, the program every user executes first, from another `continuous` release.
- `scripts/ci/build-qtkeychain.sh:9` clones QtKeychain by tag name; it stores the sign-in token. `scripts/ci/install-qt-linux.sh:15` installs `aqtinstall` without a version. Homebrew's Qt floats (R3B-4). The OpenSSL binaries are pinned by a short id (R3B-6).
- `.github/workflows/release.yml:153-157` puts the keystore, both passwords and the alias into the environment of the whole `android` job. The steps before the build run `setup-java`, `install-qt-action` twice (which installs `aqtinstall` and its dependencies from PyPI at run time), `sdkmanager` and a `git clone` of a third-party repository. All of them can read the variables. The workflow also runs on pull requests that touch it (`:8-12`); a branch in the repository would get the secrets.
- No provenance attestation; `SHA256SUMS.txt` is unsigned (round 1 said so).

Fix: pin every downloaded tool by version and SHA-256 (the runtime through `--runtime-file`), QtKeychain by commit. Move the four `ORIEL_*` variables to the two steps that need them, and put the secrets in a GitHub environment that only tag runs may use.

### R3B-10 (low): one Java suite decides the whole ctest entry

`src/audio/CMakeLists.txt:100-103` registers `packaging/android/test/run.sh` with `PASS_REGULAR_EXPRESSION "ALL PASSED"`. With that property ctest ignores the exit code. `run.sh:7-35` runs ten suites; only the first, `OrielLogicTest` (`OrielLogicTest.java:63`), prints "ALL PASSED". The others print "ALL OK", "LogTest OK" or a count. If the first passes and any later one fails, including `ApiLevelLintTest`, the guard added for R2-6, ctest reports "Passed". Confirmed with CMake 4.5.1 and a test that prints "ALL PASSED" and exits 1: it passes. The `android` CI jobs call `run.sh` directly and do see the exit code; the `linux`, `macos` and release test-gate jobs and every developer machine do not.

The same registration passes `JAVA_HOME=${Java_JAVA_HOME}` (`:101`). CMake's FindJava does not set that variable, so the test runs with an empty `JAVA_HOME` (seen in the process list of a local run) and with whatever `javac` the configure-time `PATH` had. That is why the entry failed on the runner until `scripts/ci/build-test.sh:39-44` put a JDK on the `PATH`.

Fix: drop the property (the script already uses `set -e`), or use `FAIL_REGULAR_EXPRESSION`. Put the directory of `${Java_JAVAC_EXECUTABLE}` on the test's `PATH`.

### R3B-11 (low): the real audio path is not tested on hosted runners, and says "Passed"

- `tests/audio/tst_qtoutput.cpp:44` skips the whole test without `ffmpeg`, `:58` and `:88` skip without an audio device. `.github/workflows/ci.yml:64-66` and `:130` install neither. In the last green GitHub run `tst_qtoutput` took 0.02 s on both Linux jobs and 0.11 s on macOS, `tst_avplayeroutput` 0.08 s; on the Linux runner, where it plays, it takes 5.4 s. ctest prints "Passed" for a test binary in which everything was skipped.
- `tst_qtoutput.cpp:71-72` and `:100` (and the same lines of `tst_avplayeroutput.cpp`) turn "the player reported an error" and "the position did not move in 1.5 s" into a skip. That is the regression this test exists for.
- Only `core_gateway_live` sets `SKIP_RETURN_CODE` (`tests/app/CMakeLists.txt:93`). The other seven live tests and the audio tests show as passed when they did nothing.

Fix: on a machine that has a device and media, fail instead of skip (an environment variable can say "this runner must play"). Give skip-only binaries a skip exit code so ctest prints "Skipped". Install `ffmpeg` in the workflow or commit a two-second fixture.

### R3B-12 (low): development build id in release files from Forgejo

`cmake/OrielVersion.cmake:52-69` treats a build as a release when `ORIEL_RELEASE=ON` or `HEAD` is at a `v*` tag. The Forgejo jobs fetch one commit by SHA (`.forgejo/workflows/release.yml:147-149`, `:222-224`), so the tag is not in the clone, and `packaging/linux/build-appimage.sh:15`, `packaging/macos/build-dmg.sh:25` and `packaging/windows/build-windows.ps1:28` pass only `-DABP_VERSION`. The dry-run log shows `oriel 0.2.0+9dd3334` for the AppImage and `oriel 0.2.0` for the Android build, which does pass `ORIEL_RELEASE=ON` (`scripts/build-android-release.sh:30`). `docs/releasing.md:25` and `:69` promise a plain version. On GitHub the tag exists in the checkout, so it works there.

Fix: pass `-DORIEL_RELEASE=ON` from the three packaging scripts when a version argument is given, or from the release jobs.

### R3B-13 (low): GitHub release details

- `.github/workflows/release.yml:239` marks the Windows job `continue-on-error`. For such a job the `needs` context reports `success` after a failure (stated from GitHub's documented behaviour of job-level `continue-on-error`, not run). The step at `:284-289` compares `needs.windows.result` with `success`, so the warning it was added for would never appear and the draft would silently have no Windows files.
- `gh release create` at `:305-307` does not look for an existing draft, and GitHub allows several drafts for one tag, so a re-run adds another one (not run). The Forgejo script posts a new release in the same way (`scripts/ci/forgejo-release.sh:21`) and is expected to be refused when one exists (not run). Neither reuses the draft, and a Forgejo run that failed half way leaves a draft with some files and no checksum file.
- The `dry_run` input (`:15-18`) changes nothing: the `release` job needs a tag push in any case (`:273`).

Fix: report the Windows outcome through a job output set by a step. Look for an existing draft before creating one. Remove the input.

### R3B-14 (low): shell text built from the tag name, and pull requests on host runners

- `.forgejo/workflows/release.yml:68` and `:70` paste `github.ref_name` and the `tag` input into a shell line before `check-tag-version.sh` has looked at them. A tag name may contain `$( )`, backquotes and `;`. `.github/workflows/release.yml:49` does the same with the input. Only someone with write access can push a tag or start a run, so this is hardening: pass the values through `env:`.
- `.forgejo/workflows/ci.yml:16` runs pull requests on runners that execute as the owner's user on his own machines, with no container, and one of them is where the upload keystore is meant to live (`docs/ci.md:51`). That is fine while the instance has one user. It stops being fine the day the Forgejo repository takes pull requests from anyone else.
- The checkout puts the job token on the `git` command line (`-c http.extraheader=...`), where other local users can read it in the process list while the fetch runs.

### R3B-15 (low): 0.2.0 is not ready to tag

- `CHANGELOG.md:7-10`: `[Unreleased]` has two entries that are in the tree. A tag at `HEAD` ships them and the release notes leave them out.
- None of the round-2 fixes is listed: the Android 9 to 12 token-vault fix (`aa58457`, "no sign-in survived a restart"), token rotation and session expiry, the first-run gateway pairing, per-account downloads, the key-store error handling, the "Up next" prompt, the restore splash on the phone, the reader's finish rule, the sleep timer, download removal confirmation.
- `:12` is dated 2026-12-20. `:16` and `:63` are headings that say "0.2.0 is still not tagged"; they would be published as the notes of 0.2.0. `:156` ("only the macOS dmg script has been run") and `:177` ("offline listening position is not uploaded; ... placeholder icon") are stale. The section has three "Added", two "Changed" and two "Fixed" headings and is 41 KB.
- `scripts/ci/check-tag-version.sh:12-14` only checks that the section exists and is not empty.

Fix: one editing pass before the tag. Let the tag check fail when `[Unreleased]` is not empty and when the section date is not today.

### R3B-16 (low): notices against packages

- Qt version. `THIRD-PARTY-NOTICES.md:50-51` and `:99-105` give Qt 6.12.1 and its source address and promise that "release builds state their exact Qt version in the release notes"; `docs/licensing.md:90-91` requires it. Neither release workflow writes a Qt version into the notes (`scripts/release-notes.sh`, the fixed footer at `release.yml:293-297`). The Windows files are built with Qt 6.10.3 (`release.yml:245`, `windows.yml:25`), the dmg with Homebrew's current Qt. For those packages the source offer points at another version.
- `third_party/qrcodegen` is compiled into every build (`src/api/CMakeLists.txt:41`) and nothing in the product calls it any more (the only reference outside `src/api/qr_code.*` is an unused include at `src/api/gateway_manager.cpp:3`; `tests/api/tst_gateway.cpp:449` asserts that no QR data is produced). The notices still say it "draws the pairing QR code" (`:30`). Its MIT terms ask for its copyright line in every copy; `LICENSES/MIT.txt` has Oriel's line only. Remove the library, or add its notice the way micro-ecc has one.
- `THIRD-PARTY-NOTICES.md:4-5` says nothing is copied into the source tree; `:29-30` list two vendored libraries.
- QtKeychain: built as 0.15.0 for GitHub packages, bundled as 0.18.0 from the host by the Forgejo AppImage (R3B-2) and by the dmg (Homebrew). The notices give no version.
- `docs/licensing.md:108-110` says the FFmpeg check requires a bundled FFmpeg on Linux and macOS; `packaging/macos/build-dmg.sh:54-56` defaults to not requiring one, correctly, since Homebrew's Qt Multimedia has only the AVFoundation plugin (checked on the Mac runner).
- `docs/licensing.md:152-156` lists the AppImage inventory as not done. It now exists for the Forgejo build (R3B-2) and shows libraries under licences the notices do not carry a row or a text for.

### R3B-17 (low): Windows installer and portable zip

- `packaging/windows/installer.nsi:31` lets the user choose the folder and `:60` removes it with `RMDir /r "$INSTDIR"`. If a folder that already held other files was typed in, uninstalling deletes them. Remove only what was installed, or refuse a folder that is not empty at install time.
- `packaging/windows/build-windows.ps1:43` calls `windeployqt --compiler-runtime`. For a release build with MSVC that copies the redistributable installer `vc_redist.x64.exe` into the folder, not the runtime DLLs (windeployqt source, from memory). Neither the zip nor the installer runs it, so on a Windows without the Visual C++ runtime `oriel.exe` does not start (not observed; nobody has started it anywhere). Copy the runtime DLLs next to the executable instead.
- The comments "UNVERIFIED: never run on Windows" at `build-windows.ps1:7` and `packaging/check-ffmpeg-license.ps1:5` are out of date: both ran in the `Package` step of `windows.yml`, which succeeded on 2026-12-25.

### R3B-18 (low): minimum versions

- `README.md:61`, `CONTRIBUTING.md:7`, `docs/build.md:7` and `CMakeLists.txt:31-36`, `:55` say Qt 6.5. CI builds 6.12.1 and, for Windows, 6.10.3. `src/reader/system_tts_engine.cpp:17` uses `QTextToSpeech::engineCapabilities()` and `Capability::PauseResume` (Qt 6.6, from memory), so Qt 6.5 with the speech module installed should not compile. `qml/mobile/MobileWindow.qml:189-192` uses the `SafeArea` attached type (Qt 6.9, as its own comment at `:87` says); with an older Qt the phone shell gets binding errors and zero insets. `docs/build-windows.md:49` records a 6.10-only failure that was found by accident. Nothing tests the lower bound.
- `CMakePresets.json:2-3` declares schema version 6, which needs CMake 3.25, while the same file, `CMakeLists.txt:2` and the README say 3.21. The file uses nothing newer than schema 3. With CMake 3.21 to 3.24 (Ubuntu 22.04 has 3.22) `cmake --preset dev`, the first command the README gives, is refused.

Fix: state the versions that are built in CI as the minimum, or add a job with the oldest ones. Set the preset schema to 3.

### R3B-19 (low): documentation against the tree

| Where | Says | Is |
|---|---|---|
| `SECURITY.md:34` | the desktop form does not warn about plain http yet | it does (`README.md:88`, `docs/known-gaps.md:21`) |
| `docs/known-gaps.md:6`, `:32`; `docs/build.md:42`; `docs/build-windows.md:3`; `README.md:79`; `CONTRIBUTING.md:54`; `docs/licensing.md:144-147` | Windows was never built, the packaging never ran | built and packaged in CI (`docs/build-windows.md:42-52`, `README.md:17`) |
| `README.md:17`; `.github/workflows/windows.yml:31` | "two or more" and "four" Windows tests fail | `docs/build-windows.md:55-59`: unknown for the current tree |
| `docs/build.md:41` | 14 ctest entries | 55 |
| `docs/build.md:45-51` | release by hand | see R3B-8 |
| `CONTRIBUTING.md:19`, `:25` | suite list without `reader_*`, `core_*`, `remote_contract`; "two tests are skipped" | 55 entries; nine opt-in live tests (`docs/testing.md:35`) |
| `CONTRIBUTING.md:62`; `docs/play/privacy-policy.md:5`, `:13-15`; `docs/play/listing.md:40` | Oriel talks only to the user's server | also to a gateway and to BookBridge when set up (`README.md:93`); pairing sends a device name, platform, app version and public key to the gateway (`src/api/gateway_api.cpp:68`). The privacy policy and the store listing do not mention either. |
| `docs/testing.md:3`, `:8` | 82 fixed waits | 93 |
| `docs/ci.md:116` | actions pinned by tag | pinned by SHA |
| `docs/ci.md:3`, `:72` | GitHub workflows do not run | true only while the repository is private |
| `docs/build-macos.md:38`, `:66` | signing not done | `README.md:21` says the maintainer signs by hand |
| `docs/build-macos.md:27`, `:33` | minimum macOS 13 | R3B-4 |
| `packaging/macos/Info.plist.in:8` | "PLACEHOLDER id" | the id is final (`docs/build-macos.md:33`) |
| `README.md:42` | "TODO: add screenshots" | the public front page has no picture |

### R3B-20 (low): hygiene before publishing

- Internal details in tracked files. `.forgejo/workflows/ci.yml:7-8`, `release.yml:3-8`, `:29`, `:173`, `:240`, `scripts/ci/android-check.sh:5` and `docs/ci.md:3`, `:11-13`, `:39`, `:53`, `:57`, `:137` name the three private runner machines and what they are used for at home, the owner's user name, the owner path of the private Forgejo repository, and private tools and repositories. None of it is a secret. Decide whether it should be public; GitHub ignores `.forgejo/`, so the directory could stay out of the public tree, and `docs/ci.md` could describe the runners by role.
- `docs/review-fable-2026-12-24.md`, `docs/review-fable-round2-2026-12-24.md` and this file describe the companion gateway, which is a private repository, including limits that are still open (pairing can be blocked by filling the pending cap; `docs/known-gaps.md:28` adds that no rate-limit rule is installed). Publish them on purpose or keep them out. Both earlier reports refer to a handoff note that is not in the tree.
- No `.gitattributes`. Line endings of the shell scripts, the NSIS and PowerShell files and the JSON fixtures depend on each contributor's Git settings. Add `* text=auto eol=lf` and mark `*.epub`, `*.png`, `*.jpg`, `*.ico` binary.
- SPDX. `docs/licensing.md:8-10` says every first-party source file has the line. `scripts/add-spdx-headers.py:15-19` does not look at `mockups/`, `tools/` or `cmake/`, nor at `.java`, `.py`, `.gradle`, `.nsi`, `.rc` or `.yml`. Its own dry run lists two files today (`packaging/android/test/run.sh`, `qml/mock/MockData.js`), and `scripts/ci/verify.sh:40-41` never fails on it. Without the line: 13 QML files in `mockups/tests/` (the UI suites that CI runs), the render programs, `installer.nsi`, `oriel.rc`, most of `tools/`.
- Repository settings that only exist after the switch: private vulnerability reporting (`SECURITY.md:36-38` is a reminder to the maintainer inside a public policy; remove it once done), a ruleset for `master` and for `v*` tags (none today), Dependabot alerts. `docs/ci.md:139-154` has the branch protection call ready.
- `.gitignore` could also name `*.mobileprovision`, `*.p8`, `*.cer` and `google-services.json`.
- `scripts/build-android-release.sh:13` builds release artifacts in a fixed directory under `/tmp` by default; the CI wrapper passes a workspace path. Use `mktemp -d` or the build tree for manual runs too.

### R3B-21 (low): smaller test items

- `remote_contract` keeps a retry in the GitHub workflow (`.github/workflows/ci.yml:103-104`) for `listeningMovesLastUpdate` (`tests/remote/tst_remote.cpp:676-710`); the Forgejo job has none. 40 runs of that function on the Linux runner at a load average near 60 all passed: not reproduced, no cause found. Two things to tighten anyway. The test adds a book with `core->setBooks()` (`:686-690`) behind the back of `LibraryCatalog`, whose `publish()` (`src/api/library_catalog.cpp:207-214`) replaces the whole list on every library answer; with one mock library that happens once, but any second load would drop the book. And a retry that turns the job green hides the evidence: annotate the run when a retry was needed and keep `LastTest.log`.
- `tests/app/tst_remote_access.cpp:494` builds a `Session` without settings. `src/api/session.cpp:34` then opens the real `oriel/oriel` settings of the user who runs the tests and writes a device id into them when none is there (`:38-43`). Pass a temporary file like every other test does. On Linux `scripts/ci/build-test.sh:62` hides this with its own `XDG_CONFIG_HOME`; on macOS, in the GitHub workflow and with `ctest --preset dev` nothing does.
- `scripts/ci/verify.sh:24-25` skips the workflow YAML check when PyYAML is missing and still passes.
- No compiler warning flags, no sanitizer build, no `qmllint` and no static analysis anywhere (`CMakeLists.txt`, the workflows). The project has its own DEFLATE, zip and XML readers for files from the network, and its one known flake was a heap use-after-free. The sanitizer run made for this review was clean on 13 test binaries, so a sanitizer `ctest` job on Linux would start green and is cheap.
- `tests/reader/tst_features.cpp:169` asserts that the event loop was never held for 400 ms while a search runs. It is a fixed wall-clock budget, unlike the scaled ones in `tests/reader/tst_perf.cpp:60-66`; it measured 440 ms in the sanitizer build under load. 60 runs of the normal build under the same load passed, so this is a candidate for a throttled runner, not an observed flake. Scale it like the others.
- `packaging/android/test/ApiLevelLintTest.java:16-31` is a list of ten patterns. The Android Gradle plugin's own lint (`NewApi`) checks every call against `minSdk` and is not run.
- `tests/audio/tst_qtoutput.cpp` plays through the default output device of the Linux runner, which is a desktop in use.

### R3B-22 (low): `api_extras` is flaky under load, and the cause is in the skew estimate

Found by running `ctest -j8` three times on the loaded runner: the third round failed `TstExtras::syncUploadsWhenServerIsOlder` at `tests/api/tst_extras.cpp:136` ("Actual (ok.size()): 0, Expected: 1"). 150 runs of that function alone gave 2 more failures with the same line.

Cause, read from the code:

- `AbsClient::noteServerDate` (`src/api/abs_client.cpp:122-132`) takes "server `Date` header minus local clock now" as the clock skew and averages it with the previous value. The header has a resolution of one second and is read after the answer has travelled, so with equal clocks the sample is anywhere between 0 and minus (1000 ms plus the latency). The comment says latency under a second is ignored; nothing in the function ignores anything.
- `EbookPendingStore::decide` (`src/api/ebook_pending.cpp:68`) lets the local position win when `local.savedAt + skew >= serverLastUpdate`.
- The test saves locally at t = 2000 ms against a server row of t = 1000 ms (`tst_extras.cpp:133-135`). The local side wins only while the skew sample is above -1000 ms. When the wall clock is in the last few milliseconds of a second and the answer takes that long to arrive, the sample drops below -1000, the server wins, `ebookProgressDelivered` never comes and the wait at `:136` runs out. The failure rate is the delay in milliseconds divided by 1000.

`tests/api/tst_audio_sync.cpp:255-270` has the same shape with a 2 s margin, and `api_audio_sync` is one of the tests `docs/ci.md:34` lists as failing on the throttled Mac runner, which fits. The Linux CI job runs under `nice -n 19` on a desktop in use and has no retry, so this will show up there now and then.

Fix: in the tests, use margins far above the error of the estimate or set the skew directly. In the client, subtract half the round-trip time from the sample, keep the sample with the smallest latency instead of a running average, and treat a result below a few seconds as zero. The last point also removes a small bias in real conflict decisions on slow links (application logic, noted here only because it is the cause).

## 3. Order of work before the repository is public

1. R3B-3, then R3B-1: clean the two paths out of the history, publish into a new repository, set its security settings.
2. R3B-20: decide what internal material is published (the Forgejo workflows, the runner descriptions, the review reports).
3. R3B-8, R3B-2, R3B-7: choose the pipeline that makes the public files, make the AppImage right, add a start test per package.
4. R3B-5, R3B-6: the Android key and the OpenSSL version, before the first APK is offered.
5. R3B-4: the macOS minimum.
6. R3B-15: the changelog, last, on the commit that will be tagged.

## 4. Checked and found sound

- No secret in the tree or in the text history of `origin/master`: no private key, no token-shaped string, no JWT; every UUID is a synthetic version-5 id or an obvious placeholder; hosts are `example.com`, loopback and documentation addresses. Fixtures are synthetic.
- Workflow permissions are `contents: read` at the top; only the draft-release job has `contents: write` and only the gate has `actions: read`. No `pull_request_target`. The two expressions used in `ci.yml` scripts are not attacker-controlled.
- `SHA256SUMS.txt`: the GitHub job hashes the downloaded artifacts (the glob is expanded before the file exists, so it does not list itself); the Forgejo job downloads the uploaded assets again and hashes those, which is the stronger of the two.
- `scripts/ci/check-tag-version.sh` and `scripts/release-notes.sh` do what they say: tag shape, equality with the CMake version, a non-empty section. `ctest -R core_version` covers the version rules.
- Development hooks (`ABP_DEV_*`) are inside `#ifdef ABP_DEV_TOKEN` in `src/app/main.cpp` and the option is off by default.
- Signing material is read from outside the tree (`packaging/android/build.gradle:21-31`), `.gitignore` covers it, and no keystore or properties file is tracked.
- The FFmpeg check works on what it looks at, and macOS bundles no FFmpeg.
- No font file is tracked, and the interface icons are the project's own path data (`qml/components/Glyph.qml`), not a third-party icon set.
- The vendored sources are unmodified: all seven files of `third_party/micro-ecc` are byte-identical to upstream at commit `24c60e2`, and both files of `third_party/qrcodegen` to upstream `master` (downloaded and compared on 2026-12-25). The notices name the micro-ecc commit and no qrcodegen version.
- Tests pass their own settings files and directories almost everywhere. A full `ctest` run with scratch config, data and cache homes left exactly one application file behind (`oriel/oriel.conf`, the exception in R3B-21); the rest was font and shader caches.
- Tests listen on ephemeral ports only; the one fixed port is in the opt-in gateway rig. Three parallel rounds showed no port or file collision.
