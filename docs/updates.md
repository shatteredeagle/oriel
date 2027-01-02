# Updates

Settings, Updates (desktop and phone) is the app's only built-in network endpoint. It asks GitHub whether a newer Oriel exists and, when you press Update, fetches it. The code is `src/app/update_checker.{h,cpp}`; the tests are `tests/app/tst_update.cpp` (logic, no network) and `mockups/tests/tst_updates.qml` (the controls).

## What it does

1. **Check.** `GET https://api.github.com/repos/shatteredeagle/oriel/releases/latest`. GitHub's `/latest` returns only the newest published, non-draft, non-pre-release release, and the parser refuses a draft or pre-release anyway. The request has the user agent `Oriel/<version>`, an `Accept` header, no token, no cookie, no body. Short timeout (20 s without data), answer capped at 1 MB.
   **Include release candidates (optional, off by default).** Settings, Updates has a switch "Include release candidates" (phone and desktop; stored as `updates/includePrereleases`). Release candidates are published as GitHub pre-releases, which `/latest` never returns, so with the switch on the check is `GET https://api.github.com/repos/shatteredeagle/oriel/releases?per_page=15` instead: still one request per check, the same six-hour throttle, the same user agent, no token, answer capped at 4 MB. Drafts are ignored, pre-releases count, and the highest semantic version (0.3.2-rc.7 above 0.3.2-rc.6, 0.3.2 above 0.3.2-rc.7) that is newer than the running version is offered; at most the first 100 entries are read. Everything after the answer is the same as for a stable release: tag, asset name and URL checks, host allow-list, checksum, no update for Play builds. With the switch off the request and the parser are exactly the `/latest` ones above; a running release candidate with the switch off simply finds no newer stable release.
2. **Compare.** Semantic versions (`v` prefix and build metadata ignored, pre-release rules per semver.org), numeric not textual (0.2.10 is newer than 0.2.1). A release that is not newer than the running version is ignored.
3. **Show.** "You are on the latest version 0.2.1", or "Version 0.3.0 is available" with an excerpt of the release notes, or a readable error: offline, timeout, rate limited (HTTP 403/429 or `X-RateLimit-Remaining: 0`), no release (404), GitHub trouble (5xx), unreadable answer.
4. **Update** (only after you press the button, never automatically): download `SHA256SUMS.txt` of the same release, download the file for this platform, compare its SHA-256 with the listed one (and its size with the size GitHub lists). A mismatch, a missing checksum file or a missing entry deletes the download and installs nothing.

## When it checks

- On start, five seconds after the window is up, never blocking it, when "Check for updates on start" is on (default) and no check ran in the last six hours (the time of the last attempt is kept in the app's settings, so restarts do not re-ask). At most one automatic check per launch. If a newer version is found, a small notice with a Settings shortcut appears.
- "Check now" always asks, whatever the interval.
- Failed attempts count towards the six hours, so an offline or rate-limited start does not hammer the API.

## Network rules

Only `https` on `github.com`, `api.github.com`, `objects.githubusercontent.com` and `release-assets.githubusercontent.com`, default port, no credentials in the URL. Redirects are not followed by Qt: `HttpFetcher` follows them itself (at most six) and applies the same rule to every hop, so a release asset URL, or a redirect, pointing anywhere else is refused. Asset URLs in the release JSON are dropped unless they pass the rule; asset names with a path or a leading dot are dropped. The manager is the app's usual `makeNam()`, but every request carries `RequestGate::kControlRequest` (as the gateway pairing calls do), so the Cloudflare Access gate adds no headers and does not read a GitHub refusal as "the app is blocked".

## Per platform

| Platform | File chosen (release asset) | Update button | What happens |
|---|---|---|---|
| Linux, running as an AppImage (`$APPIMAGE` set, x86_64) | `oriel-<v>-x86_64.AppImage` | "Update" | Downloaded next to the running AppImage as a hidden `.part` file, verified, checked to be an ELF program, made executable and moved over the old file with one atomic rename (the running copy keeps working). Then "Restart now" starts the new file and quits. If the folder is not writable the button becomes "Open release page". |
| Linux, anything else (deb/source/dev build) | none | "Open release page" | Opens the release page in the browser. |
| macOS | `oriel-<v>-macos-<arch>.dmg`, or `...-macos-<arch>-unsigned.dmg` when the release was not notarized (the one for this CPU if there are several) | "Update" | Downloaded to the Downloads folder, verified, opened; drag Oriel to Applications. |
| Android | `oriel-<v>-android-arm64.apk`, or `...-android-arm64-debug-signed.apk` (never the `.aab`) | "Update" | Downloaded to the app's private `files/updates/`, verified, then `org.oriel.UpdateInstall` hands it to the system installer (`ACTION_VIEW`, `application/vnd.android.package-archive`, through the existing FileProvider `<applicationId>.qtprovider`). If Android has not yet allowed Oriel to install apps, the "install unknown apps" page of Oriel opens and the message tells you to press Update again. Android only accepts an APK signed with the same key as the installed app; an update signed with another key (for example a debug-signed file over an upload-key install) is refused by the system, not by Oriel. |
| Windows | none yet | "Open release page" | Opens the release page. |
| iOS | none | no Update button | The check and the switch stay; there is nothing to install from GitHub. |

If a release has no file for the platform, Update says "Open release page" and opens the page.

## Google Play

A copy installed by Google Play must not update itself. Settings, Updates is then hidden entirely and nothing is ever fetched: the app asks `PackageManager` for the installing package and compares it with `com.android.vending` (`UpdateInstall.isPlayInstall`, logic in `UpdateLogic.isPlayInstaller`, tested by `UpdateLogicTest`). A build made with `-DORIEL_PLAY_BUILD=ON` does the same with no runtime check. See `docs/play/data-safety.md`, including the `REQUEST_INSTALL_PACKAGES` note for the Play manifest.

## Where it runs (Android processes)

The Android UI process and the `:core` process are separate (`docs/mobile/ipc-protocol.md`). The check, download and verification run in the **UI process**: it owns the Activity context the installer intent and the "install unknown apps" settings page need, the update has nothing to do with playback or the library, and a core restart must not interrupt a download the user is watching. `UpdateChecker` is therefore created in `main.cpp` next to `PlatformServices` and `AppInfo` in both launch modes (in-process and `--remote`) and published as the `updates` context property; the headless core never touches it. The download is not a background job: if the app is closed during it, the partial file is discarded on the next Update.

## Privacy

Sent: one HTTPS GET per check (and the downloads on Update) with `User-Agent: Oriel/<version>`; GitHub sees the IP address of the connection like any web server. Not sent: any account, token, device id, library data, server address. The switch only turns off the automatic check; "Check now" and "Update" are explicit actions.

## Tests and what is not covered

`tst_update` (ctest `core_update`): the release-candidate list (malformed, empty, drafts only, pre-releases only, mixed, highest not first, lower than running, hostile assets, very large list), the switch default and persistence and that off still uses `/latest`; version compare (including 0.2.1 vs 0.2.10, `v` prefix, pre-release suffixes), release JSON (malformed, draft, pre-release, hostile asset names and URLs), asset choice per platform, `SHA256SUMS.txt` parsing, URL allow-list, the on-start policy (switch, once per launch, six hours across restarts), and the whole check, download, verify, install flow against a fake network for Android, macOS, AppImage, Windows, iOS and Play. `tst_updates.qml`: the Settings controls on desktop and phone against `MockUpdates`.

Not covered by any automatic test: the real GitHub call, the real redirect to the asset host, a real AppImage replacement and restart, a real Android install (system dialog, FileProvider URI, permission page), and the macOS dmg open. Those need a published release and a device.
