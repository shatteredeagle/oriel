# Continuous integration and releases

GitHub Actions, in `.github/workflows/`. The repo is private, so minutes are billed: Linux 1x, Windows 2x, macOS 10x. No secret is stored in the tree.

## Workflows

| Workflow | Runs on | What it does |
|---|---|---|
| `ci.yml` | push to `master`, every pull request, manual | Linux x64 and arm64 (`ubuntu-latest`, `ubuntu-24.04-arm`) and macOS: build with Ninja and ccache, `ctest --output-on-failure`, `bash mockups/tests/run.sh` (a11y lint and the QML suites). Test logs are uploaded on failure. macOS runs on pull requests only when `src/ qml/ tests/ third_party/ cmake/ mockups/`, `CMakeLists.txt`, `CMakePresets.json` or `ci.yml` changed; always on `master`. |
| `android.yml` | push to `master`, tags `v*.*.*`, pull requests touching Android, `src/`, `qml/` or CMake files, manual | Java unit tests (`packaging/android/test/run.sh`) and the arm64 debug APK (artifact `oriel-android-arm64-debug-apk`, kept 14 days). |
| `windows.yml` | push to `master`, pull requests touching `src/`, CMake or `packaging/windows/`, manual | Windows x64 build, ctest, portable zip and installer. `continue-on-error: true`: it reports and never blocks. Findings: [build-windows.md](build-windows.md). |
| `release.yml` | tags `v*.*.*`, manual (`dry_run`) | See below. |

Qt is 6.12.1 everywhere except Windows (6.10.3: aqtinstall 3.3.0 cannot list Qt 6.11+ for Windows). Linux and Android use `jurplel/install-qt-action` with the modules `qtmultimedia qtwebsockets qtimageformats qtspeech` (Android also builds a host `gcc_64` Qt). macOS uses Homebrew Qt and qtkeychain, the same toolchain as the dev Macs and `packaging/macos/build-dmg.sh`, so it follows whatever Qt Homebrew ships. QtKeychain is built from source against the installed Qt by `scripts/ci/build-qtkeychain.sh` (a distro package would link a different Qt) and cached.

Tests that need a network or a live server are opt-in already and are not enabled in CI. Tests run with `QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software`.

## Release (`release.yml`)

1. The owner tags: `git tag -a vX.Y.Z -m "Oriel X.Y.Z" && git push origin vX.Y.Z` ([releasing.md](releasing.md)). Nothing else creates tags.
2. `verify` runs `scripts/ci/check-tag-version.sh`: the tag must be `vX.Y.Z[-pre]`, X.Y.Z must equal `project(oriel VERSION ...)` in `CMakeLists.txt`, and `CHANGELOG.md` must have notes for it (`scripts/release-notes.sh`).
3. Builds: Linux AppImage (`packaging/linux/build-appimage.sh`), macOS dmg, Android release APK and AAB, Windows zip and installer (experimental, may be missing).
4. A draft GitHub Release is created with the changelog section as notes and `SHA256SUMS.txt`. The owner reviews and publishes it. A tag with a suffix (`v0.3.0-beta.1`) becomes a draft pre-release.

Files are labelled by what they are:
- macOS dmg: `...-unsigned.dmg`. Ad-hoc signed only, not notarized. The owner signs and notarizes locally (`MACOS_SIGN_IDENTITY`, see [build-macos.md](build-macos.md)) and replaces the asset.
- Android: `...-debug-signed.apk/.aab` unless the keystore secrets below exist (`...-upload-key...`). A debug-signed AAB cannot go to Play.

Dry run: Actions, release, Run workflow, keep `dry_run` ticked (optionally set `tag`). It runs every build and uploads the artifacts to the run page, and creates no release. The `release` job only runs for a real tag push.

### Secrets (set by the owner, none are created by CI)

Repository settings, Secrets and variables, Actions. Optional, for an upload-signed Android release:

| Secret | Content |
|---|---|
| `ORIEL_KEYSTORE_BASE64` | `base64 -w0 upload.jks` |
| `ORIEL_KEYSTORE_PASSWORD` | keystore password |
| `ORIEL_KEY_ALIAS` | key alias |
| `ORIEL_KEY_PASSWORD` | key password |

How to make the keystore: [play/signing.md](play/signing.md). Without them the build still succeeds and says so in a notice. The release job needs only the automatic `GITHUB_TOKEN`; no PAT.

## Security and hygiene

- Every workflow sets `permissions: contents: read`; only the release job gets `contents: write`.
- Actions are pinned to exact version tags. Dependabot (monthly, one grouped PR for all actions) proposes updates. Pin third-party actions to a commit SHA if you want stronger guarantees (`pin-github-action` does it).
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

Android, AppImage and dmg packaging: [build-android.md](build-android.md), `packaging/linux/build-appimage.sh`, `packaging/macos/build-dmg.sh`. On the herdr box use `labrun` for the builds.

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

- macOS `ctest` retries only `remote_contract` (`--repeat until-pass:3`): `listeningMovesLastUpdate` failed once on the hosted runner (a book not yet present) and is not understood. A retry shows as `Test Passed` after a `Failed` line in the log: if it starts needing the third attempt, look at it. `downloads_manager` no longer retries: its intermittent SIGABRT/SIGSEGV was the test fixture `MockHttp` freeing its connection table before its child sockets (heap use-after-free in `~MockHttp`), fixed in `tests/downloads/mock_http.h` and covered by `mockServerTeardownWithLiveConnections`.
- `tests/remote` `positionIsPushedOnlyWhileVisible` compared a throttled push for exact equality; it now allows one throttle window of lag.
- `release.yml` also runs (as a dry run, no release) on a pull request that changes it or `scripts/ci/`, so a change to the release path is tested before a tag needs it. The macOS smoke test (`packaging/macos/smoke-test.sh`, needs a window server) is skipped there (`SKIP_SMOKE=1`); run `packaging/macos/build-dmg.sh` locally before a real release.
- Aqtinstall cannot install Qt 6.11+ for Windows yet, so Windows is on Qt 6.10.3 ([build-windows.md](build-windows.md)).
