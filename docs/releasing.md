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

Work on `master` (or a release branch for a patch to an older line). The owner tags; nobody else should create the tag.

1. **Changelog.** In `CHANGELOG.md` move the entries under `## [Unreleased]` into a new `## [X.Y.Z] - YYYY-MM-DD` section (Keep a Changelog headings: Added, Changed, Deprecated, Removed, Fixed, Security) and leave `[Unreleased]` empty. Write for users. `scripts/release-notes.sh X.Y.Z` must print the section; the release job uses it as the release text.
2. **Bump the version** in `project(oriel VERSION X.Y.Z ...)` in `CMakeLists.txt`. Nothing else holds the number (the examples in `docs/build-*.md` are samples). If this is a pre-release, add the suffix at build time as above or tag it `vX.Y.Z-beta.1`.
3. **Check the rules.** Android versionCode: it must be greater than the last published one, which the formula guarantees when the semver increased. If the IPC protocol or a file format changed, confirm the bump level.
4. **Test.** Configure a clean build directory with `-DORIEL_RELEASE=ON`, build, run `ctest` and `bash mockups/tests/run.sh`. `ctest -R core_version` checks that the version is valid semver and equals the CMake version.
5. **Commit** the changelog and version bump together: `Release X.Y.Z`.
6. **Tag** (owner): `git tag -a vX.Y.Z -m "Oriel X.Y.Z"` on that commit, then `git push origin vX.Y.Z`. `HEAD` at an exact `v*` tag makes any build from it a release build (no build id).
7. **CI builds the artifacts.** Pushing the tag runs `.github/workflows/release.yml` (see [ci.md](ci.md)): it checks the tag against the CMake version and the changelog, builds the AppImage, an unsigned macOS dmg, the Android APK and AAB and (experimental) Windows, and opens a draft GitHub Release. Review it, replace the macOS dmg with your signed and notarized build, and publish. To build by hand instead: **Package** from the tag with the scripts in `packaging/` (they take the version from the tag or from `CMakeLists.txt`); see `docs/build-*.md`. For Android build the APK with the same checkout; the manifest takes `versionName` and `versionCode` from CMake.
8. **Release checklist, pins.** Before tagging, look at the pinned inputs: OpenSSL for Android (`scripts/ci/build-android-openssl.sh`: still a supported branch?), linuxdeploy, its Qt plugin and the AppImage runtime (`packaging/linux/build-appimage.sh`), QtKeychain (`scripts/ci/build-qtkeychain.sh`), aqtinstall (`scripts/ci/install-qt-linux.sh`). Each is pinned by tag/commit and SHA-256 and nothing proposes updates.
9. After the release, the next work goes under `[Unreleased]`. A patch release of an older line is cherry-picked onto a branch from the tag.

Tagging is deliberately left to the project owner. The tag `v0.2.0` has not been created: the tree is at 0.2.0 and waits for it.
