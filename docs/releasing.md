# Releasing Oriel

Oriel uses [Semantic Versioning](https://semver.org/). Until 1.0.0 the rules are the pre-1.0 reading of semver: the middle number is the one that carries features, the last carries fixes, and anything may change between minor versions as long as the changelog says so.

## The version, in one place

`project(oriel VERSION X.Y.Z)` in the top-level `CMakeLists.txt` is the single source of truth. Everything else is derived from it by `cmake/OrielVersion.cmake`:

| Where | What it gets |
| --- | --- |
| `abp::AppInfo` (QML context property `appInfo`, `ABP_VERSION` compiled in) | `0.2.0`, or `0.3.0-beta.1` for a pre-release |
| Settings, About (desktop and phone) | `Oriel 0.2.0`, with the build id on a second line; a tap or click copies `Oriel 0.2.0+a1b2c3d` |
| First line of the app log, and the header of "Share log" | `Oriel 0.2.0+a1b2c3d (Qt 6.x, ...)` and `app 0.2.0+a1b2c3d` |
| Android `versionName` | the full version, `0.2.0` or `0.2.0+a1b2c3d` on a dev build (`QT_ANDROID_VERSION_NAME`) |
| Android `versionCode` | see below (`QT_ANDROID_VERSION_CODE`) |
| macOS `CFBundleShortVersionString` / `CFBundleVersion` | `X.Y.Z` (Apple only accepts numbers) |
| Windows `oriel.exe` version resource, installer, portable zip name | `X.Y.Z` numeric, full string, tag version |
| Linux AppImage and macOS dmg file names | the version |

The packaging scripts (`packaging/linux/build-appimage.sh`, `packaging/macos/build-dmg.sh`, `packaging/windows/build-windows.ps1`) read the number from `CMakeLists.txt` when no version is given, and pass it back as `-DABP_VERSION`.

### Build metadata

- **Dev build** (a checkout, no exact tag on `HEAD`, no `ORIEL_RELEASE`): `0.2.0+<shortgit>`, with `-dirty` appended when tracked files are modified, for example `0.2.0+a1b2c3d-dirty`. This is valid semver build metadata and is what a bug report should quote.
- **Release build**: plain `0.2.0`. A build is a release build when `-DORIEL_RELEASE=ON` is given or `HEAD` is exactly at a tag matching `v[0-9]*`.
- No git (a source tarball) means no build id.
- The build id is computed when CMake configures. After committing or editing, re-run `cmake` (any reconfigure) to refresh it.

### Pre-releases

Add the suffix without the dash: `-DORIEL_PRERELEASE=beta.1` gives `0.3.0-beta.1` everywhere above except the numeric-only fields (macOS bundle, Windows version numbers, `versionCode`), which use `0.3.0`. Release scripts that get a tag such as `v0.3.0-beta.1` pass `-DABP_VERSION=0.3.0-beta.1`, which overrides everything. Precedence follows semver (`0.3.0-beta.1` is older than `0.3.0`). To make the pre-release permanent in the tree, also change `project(... VERSION ...)` to the number it precedes.

### Android versionCode

`versionCode = major * 10000 + minor * 100 + patch`, so `0.2.0` is 200, `0.2.1` is 201, `0.10.3` is 1003 and `1.2.3` is 10203. It rises with every semver release, which is what Play and the package installer need.

- Minor and patch must stay below 100 (the build stops with an error otherwise).
- A pre-release has the code of its release (`0.3.0-beta.1` is 300). Two APKs with the same code cannot update one another, so a beta and its final release cannot be installed over each other as an update; give the beta a distinct patch number if that matters (`0.2.9` before `0.3.0`), or uninstall first. Play uploads only ever take final versions, so this is documented rather than encoded.
- Never reuse or lower a code once an APK with it has been published.

## What bumps what

**Major** (1.0.0 and after; before 1.0 a breaking change is a minor bump):
- A change that makes existing user data unreadable or lost without a migration: the settings file, the downloads folder layout, `catalog.json`, the position queue on disk.
- An incompatible change of the core IPC protocol (`kProtocol` in `src/app/remote/protocol.h`, see below).
- Dropping a supported platform or the minimum Qt or Android version.

**Minor** (0.X.0): a user-visible feature or a notable behaviour change (a new screen, a new setting, a reader mode, a supported server feature), new platform support, and anything that needs a migration step that the app performs itself.

**Patch** (0.0.X): bug fixes, performance, text and translation fixes, packaging fixes, dependency updates without behaviour change. No new settings and no new screens.

Documentation, tests, CI and refactoring alone do not need a release.

### Data format and IPC compatibility

- **On-disk data** (`catalog.json` has its own `version` field, the position queue, settings keys): a release must read what the previous release wrote. If that cannot hold, the migration goes in the release that changes the format and is named in the changelog; a format change that older versions cannot read is at least a minor bump, and a major bump from 1.0.
- **IPC protocol** (`docs/mobile/ipc-protocol.md`): UI and core processes of one APK always have the same version, but a desktop `--remote` UI can meet another build of the core. `kProtocol` and `kMinProtocol` are the compatibility contract, independent of the app version. Additive fields do not bump it. Bumping `kProtocol` is a minor bump (major from 1.0) of the app; raising `kMinProtocol` is breaking and needs a changelog line.
- **Server API**: Audiobookshelf compatibility is documented in `docs/api-notes.md`; supporting a newer server release is a minor bump when it adds behaviour, a patch when it only fixes a break.

## Cutting a release

This page is the single description of how a release is made. [ci.md](ci.md) describes what the workflows do, [build.md](build.md) how to build and package on a machine; neither is a release procedure.

### Which pipeline produces which files

The public release is the draft that `.github/workflows/release.yml` creates on GitHub when a tag `vX.Y.Z` is pushed to the GitHub repository. A second pipeline, `.forgejo/workflows/release.yml` on the maintainer's own Forgejo instance, runs on the same tag. Its draft is a private rehearsal and a second copy of the files; it is not what users download, and it must not be published to GitHub or attached to the public release (the file names are the same, the contents and the checksums are not).

| File | GitHub release (public) | Forgejo release (private) |
|---|---|---|
| `oriel-X.Y.Z-x86_64.AppImage` | yes | yes, but built on a host that may have a system Qt: do not publish it (round 3 review R3B-2) |
| `oriel-X.Y.Z-macos-arm64.dmg` | yes, when the Apple signing secrets are set (see below): Developer ID signed, notarized and stapled | no (not signed there) |
| `oriel-X.Y.Z-macos-arm64-unsigned.dmg` | yes, instead of the file above when the secrets are missing: ad-hoc signed only; replace it with a signed and notarized one by hand | yes |
| `oriel-X.Y.Z-android-arm64.apk` (`-debug-signed` before `.apk` for a throw-away key) | yes | yes |
| `oriel-X.Y.Z-android.aab` (Play upload only; same `-debug-signed` rule) | no: sideloaders do not need it | yes, built on the maintainer's host for the Play upload |
| Windows `...-setup.exe` and `...-portable.zip` | yes, experimental, from a job that may fail without failing the release | never: manual run only, the files stay on the machine |
| `SHA256SUMS.txt` | yes, covers the files of the GitHub draft | yes, covers the Forgejo draft only |

The names carry no suffix when a release keystore was available to the job, and `-debug-signed` for a throw-away key. A `debug-signed` APK can only be installed fresh and cannot be updated by the next release; say so in the notes, and do not offer one as the first public APK ([github-settings checklist below](#github-settings-checklist)).

The GitHub release has to be checked by hand after the files are on it: they are not started by CI. Download the AppImage on a clean Linux that is not the build machine, start it, and do the same for the dmg and the APK (an emulator or a phone). Windows files have never been started by anyone; mark them experimental in the notes.

### Steps

Work on `master` (or a release branch for a patch to an older line). The owner tags; nobody else should create the tag.

1. **Changelog.** In `CHANGELOG.md` move the entries under `## [Unreleased]` into a new `## [X.Y.Z] - YYYY-MM-DD` section (Keep a Changelog headings: Added, Changed, Deprecated, Removed, Fixed, Security) and leave `[Unreleased]` empty: `scripts/ci/check-tag-version.sh` fails the tag when it is not. Write for users, once per heading (no "still not tagged" remarks). The section is the release text (`scripts/release-notes.sh X.Y.Z` must print it), so it also states the Qt version of each package: Linux AppImage and Android 6.12.1, Windows 6.10.3, macOS "the Qt that Homebrew has on the build day" or the exact version if it was pinned. `THIRD-PARTY-NOTICES.md` promises this.
2. **Bump the version** in `project(oriel VERSION X.Y.Z ...)` in `CMakeLists.txt`. Nothing else holds the number (the examples in `docs/build-*.md` are samples). If this is a pre-release, add the suffix at build time as above or tag it `vX.Y.Z-beta.1`.
3. **Check the rules.** Android versionCode: it must be greater than the last published one, which the formula guarantees when the semver increased. If the IPC protocol or a file format changed, confirm the bump level.
4. **Test.** Configure a clean build directory with `-DORIEL_RELEASE=ON`, build, run `ctest` and `bash mockups/tests/run.sh`. `ctest -R core_version` checks that the version is valid semver and equals the CMake version.
5. **Commit** the changelog and version bump together: `Release X.Y.Z`. Wait for a green `ci` and `android` run on that commit (the release job waits for them).
6. **Tag** (owner): `git tag -a vX.Y.Z -m "Oriel X.Y.Z"` on that commit, then push it to the GitHub remote (and to the Forgejo remote if you want the rehearsal). `HEAD` at an exact `v*` tag makes any build from it a release build (no build id).
7. **CI builds the artifacts.** The GitHub workflow checks the tag against the CMake version and the changelog, builds the files in the table above and opens a draft release with the changelog section as text. Review the draft: if the dmg is named `-unsigned`, replace it with your signed and notarized build (or add the secrets below and re-run); do the start checks above, then publish.
8. **Pins.** Before tagging, look at the pinned inputs: OpenSSL for Android (`scripts/ci/build-android-openssl.sh`: still a supported branch?), linuxdeploy, its Qt plugin and the AppImage runtime (`packaging/linux/build-appimage.sh`), QtKeychain (`scripts/ci/build-qtkeychain.sh`), aqtinstall (`scripts/ci/install-qt-linux.sh`). Each is pinned by tag/commit and SHA-256 and nothing proposes updates.
9. After the release, the next work goes under `[Unreleased]`. A patch release of an older line is cherry-picked onto a branch from the tag.

To build by hand instead: run the scripts in `packaging/` from the tag (they take the version from the tag or from `CMakeLists.txt`; see `docs/build.md` and `docs/build-*.md`) and build the APK from the same checkout; the manifest takes `versionName` and `versionCode` from CMake.

Tagging is deliberately left to the project owner. The tag `v0.2.0` has not been created: the tree is at 0.2.0 and waits for it.

## GitHub settings checklist

Draft only: nothing here has been applied. Do it on the new, clean public repository (the old one still serves pre-scrub commits through pull-request refs, so it must not be made public), before the first tag.

- [ ] Description, website, and topics (for example `audiobookshelf`, `qt6`, `audiobooks`, `cpp`).
- [ ] Settings, Code security: private vulnerability reporting on (then delete the reminder in `SECURITY.md` that says to turn it on), Dependabot alerts and security updates on, secret scanning and push protection on.
- [ ] Ruleset for `master`: require pull requests or at least the status checks `linux-x64`, `linux-arm64` (not `macos`, which is skipped for pull requests that touch no native code), no force pushes, no deletion. The call is in [ci.md](ci.md).
- [ ] Ruleset for tags `v*`: only the owner may create them, no deletion, no moving.
- [ ] Actions: allow only the owner's and GitHub-owned actions, workflow permissions default to read, require approval for workflows from outside collaborators.
- [ ] A GitHub environment (for example `release`) restricted to tag runs, holding the four `ORIEL_KEYSTORE_*` secrets, so pull requests and branches never see them.
- [ ] Create the Android release keystore and add the secrets before the first tag; confirm the first APK carries the stable key (`apksigner verify --print-certs`) and write its fingerprint in the release notes.
- [ ] Wait for one green GitHub `ci` and `android` run on the new repository before tagging; the release gate needs it.
- [ ] Disable wiki and projects if unused.
- [ ] Release page after the first publish: files carry the right names, `SHA256SUMS.txt` matches the downloaded files, notes state the Qt version per file.

### macOS signing and notarization secrets (GitHub)

The `macos` job signs and notarizes the dmg when all six repository secrets exist and the run is a tag push (they are never exposed to pull requests or dry runs; same gating as the Android keystore). Add them under Settings > Secrets and variables > Actions:

| Secret | Content |
|---|---|
| `MACOS_CERT_P12_BASE64` | the "Developer ID Application" certificate with its private key, exported from Keychain Access as `.p12`, then `base64 -i cert.p12` |
| `MACOS_CERT_PASSWORD` | the password chosen at export |
| `MACOS_SIGN_IDENTITY` | the full name, e.g. `Developer ID Application: Name (TEAMID)` (`security find-identity -v -p codesigning`) |
| `APPLE_API_KEY_P8_BASE64` | the App Store Connect API key `AuthKey_XXXX.p8`, as `base64 -i AuthKey_XXXX.p8` |
| `APPLE_API_KEY_ID` | its key id |
| `APPLE_API_ISSUER_ID` | the issuer id shown on the API keys page |

With all six, the file is `oriel-X.Y.Z-macos-arm64.dmg` and the release text says it is notarized. With any missing, the job falls back to the ad-hoc `-unsigned.dmg` and the old release text. The job imports the certificate into a temporary keychain that is deleted at the end, signs the app with the hardened runtime (`build-dmg.sh`), signs the dmg, runs `notarytool submit --wait`, staples, and checks with `codesign --verify` and `spctl -a -t open --context context:primary-signature`. The notarization and signing steps cannot be tried outside a tag run on GitHub; the first tag with the secrets is the test, so check the job log and run `spctl` on the downloaded dmg.

### TestFlight (iOS, optional)

The `ios testflight` job of `release.yml` uploads the iOS app to TestFlight on tag pushes once the owner has created the App Store Connect app record for `org.oriel.client` (fallback name "Oriel Audiobooks") and added the secret `APPLE_TEAM_ID` (10 characters) next to the existing `APPLE_API_KEY_P8_BASE64`, `APPLE_API_KEY_ID` and `APPLE_API_ISSUER_ID`. The API key needs a role that allows cloud signing and upload (Admin or App Manager). Without these the job is skipped; if it fails the release is not affected (it is `continue-on-error` and the draft release does not wait for it). Details: [ios/build-ios.md](ios/build-ios.md), section "TestFlight (CI)".
