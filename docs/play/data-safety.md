# Play Console: Data safety form answers

Answers for 0.2.0, written against Google's definitions ("App content", "Data safety"). Re-check the form when the app gains a feature that sends data anywhere other than the user's server (crash reporting, casting, a cloud service). The update check (`docs/updates.md`) is such a feature in the sideloaded build and is covered below. The owner submits it; this is the draft.

## Reasoning

Google defines **collection** as transmitting user data off the device **to the developer or a third party** (including through an SDK). Oriel:

- has no developer server and no third-party SDK that sends data;
- sends account and listening data only to the addresses the user types in (the server and, when set up, an Oriel gateway that fronts it and a BookBridge ebook sync server; pairing sends the gateway a device name, platform, app version and public key), which the user (or their administrator) controls. That is the user's own backend, not the developer's, and Google's guidance treats data a user sends to their own service or between their own devices at their direction as outside "collection by the app developer" when the developer cannot access it.

So the honest answer is that **no data is collected or shared** by the developer. If Google's reviewer disagrees, the fallback answers are in the last section.

## Update check (sideloaded builds only)

Oriel has an update check against the public GitHub Releases API (`api.github.com`) and the release download hosts. It is **off for Play**: a copy whose installer is Google Play (`com.android.vending`, read through `PackageManager`, same constant as `AccessPolicy.PLAY_STORE`) hides Settings > Updates, never contacts GitHub and never offers an update, and a build made with `-DORIEL_PLAY_BUILD=ON` does the same regardless of the installer. Google Play policy forbids an app distributed through Play from updating itself by any means other than Play. The check sends a GET with the user agent `Oriel/<version>` and no identifier, so even for a sideloaded copy there is no user data collected.

Two things to do before the first Play upload that the code cannot do for you:

- Build the Play bundle with `-DORIEL_PLAY_BUILD=ON` (belt and braces next to the runtime installer check).
- The manifest declares `REQUEST_INSTALL_PACKAGES` for the sideloaded in-app update. Play restricts that permission and asks for a declaration; the Play bundle should not carry it. Remove the `uses-permission` line (or strip it with a manifest overlay) for the Play build. The update code never runs on a Play copy, but the declaration alone is enough to trigger review.

## The form

| Question | Answer |
|---|---|
| Does your app collect or share any of the required user data types? | **No** |
| Is all of the user data collected by your app encrypted in transit? | not asked when nothing is collected. (Be ready to explain: https is used when the user enters https; plain http is allowed for a LAN server the user chooses) |
| Do you provide a way for users to request that their data is deleted? | not asked when nothing is collected. In the policy: uninstall or clear storage; server data is the server owner's |
| Data types: Personal info, Financial info, Health and fitness, Messages, Photos and videos, Audio files, Files and docs, Calendar, Contacts, App activity, Web browsing, App info and performance, Device or other IDs, Location | none declared |
| Independent security review | No |
| Families / child policy | Not a Families app; target audience 18+ (see `content-rating.md`) |

## Privacy policy link

Required even with "no data collected". Use `privacy-policy.md` as hosted.

## Facts behind the answers (for the reviewer and for the owner's own check)

| Fact | Where it is verified |
|---|---|
| No analytics, crash-reporting or ad SDK: the dependencies are Qt, androidx.core, and Media3 (exoplayer, session, datasource) | `packaging/android/build.gradle`, `THIRD-PARTY-NOTICES.md` |
| Media3 / ExoPlayer talk only to the media URL given to them (the user's server); no Google Play Services needed | the same, plus no `play-services` dependency |
| Credentials in the Android Keystore; password not stored | `docs/mobile/android-design.md` section 7, `src/api/session.cpp` |
| Diagnostic log local, redacted, shared only by the user's action (`Share log`) | `docs/build-android.md` "Persistent log", `OrielLog.redact` and `LogTest` |
| Cloudflare Access headers only to the hosts the user entered (server, gateway, BookBridge), matched exactly | `docs/remote-access.md`, `RequestGate` |
| No location, contact, camera, microphone, storage-wide permissions | `AndroidManifest.xml` permission list in `release-readiness.md` |

## Fallback answers if the reviewer says user-directed sync counts

Declare, **collected: yes; shared: no; processed ephemerally: no; required** (the app cannot work without them); purpose **App functionality**, **Account management**; encrypted in transit: **No** (plain http is allowed) unless the app first disables cleartext traffic; user can request deletion: **No** (the developer has no copy; the server owner does).

| Category | Type | Why |
|---|---|---|
| Personal info | Name (user name), Email address if the server user name is an email, User IDs | Sign in to the server |
| App activity | Other user-generated content (bookmarks, positions, highlights and notes) | Sync reading and listening position |
| Audio files | Music / other audio files? no: downloads are the user's own files fetched, not uploaded | not declared |
| App info and performance | Diagnostics: only if the log is shared; not transmitted by the app | not declared |

## Other App content forms

| Form | Answer |
|---|---|
| Ads | No ads |
| App access | All functionality needs a server. Give the reviewers a demo server (public-domain books), URL and a read-only account in the "App access" instructions. The owner must provide this. See `closed-test.md` |
| Government apps, financial features, health, news | No |
| Advertising ID | Not used (declare "No"; the manifest has no `AD_ID` permission, verify in the merged manifest) |
| Target audience and content | 18 and over, or 13+; not designed for children |
| Foreground service permissions declaration | Required: see `release-readiness.md`, "Foreground service declarations" |
