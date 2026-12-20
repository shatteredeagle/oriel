# Android for Cars: media app checklist and review

Oriel is a **media app** for Android Auto (not a Car App Library template app, not Android Automotive OS). Technical design: `docs/mobile/android-design.md` section 16. Hands-on tests: `docs/mobile/auto-checklist.md`. This file is the release gate. Written 2026-12-20 from the repository and from memory of Google's documentation; **re-read the pages named below before submitting**, the car-review rules have changed more than once.

Pages to read at submission time (developer.android.com): "Build media apps for cars", "Distribute your app for Android Auto" / "Publish to Play for cars", "Car app quality guidelines" (media section, codes `VC-*` core, `MQ-*`/`MN-*` media), "Test Android apps for cars", "Desktop Head Unit".

## 1. In the app (done, verify in the AAB)

| Requirement | State | How to verify |
|---|---|---|
| `com.google.android.gms.car.application` meta-data pointing to `automotive_app_desc.xml` with `<uses name="media"/>` | done | `aapt2 dump xmltree --file AndroidManifest.xml app.aab` (bundletool: `bundletool dump manifest`) |
| `MediaLibraryService` (Media3) exported, with `androidx.media3.session.MediaLibraryService` and `android.media.browse.MediaBrowserService` actions, foreground service type `mediaPlayback` | done | same |
| Launcher icon (adaptive, monochrome layer) and monochrome attribution icon `TintableAttributionIcon` | done in A7 | `ic_oriel_notification.xml` |
| Browse tree with at most 4 root tabs, playable leaves, covers through a read-only provider, served from a snapshot so the first answer is fast and works offline | done (A3) | checklist 3 |
| Voice: "play <book>", "play an audiobook" through `onPlaybackResumption` and search | done (A3), real Assistant untested | checklist |
| No UI that needs the phone while driving: errors appear as car-readable messages, sign-in needed shows "Sign in to Oriel on your phone" | done | strings `oriel_err_*` |
| Custom actions only as additions to standard transport controls (5, slot reservation for previous / next) | done | |
| No in-car ads, purchases, web views, text entry | by design | |
| Minimum work on `onGetLibraryRoot` (package validation only) | done | `LibraryCallback` |

## 2. Play Console

1. **Release track.** Upload the AAB to a track (internal or closed testing is enough to start the car review; production is not needed first).
2. **Form factors.** Play Console, Release, **Advanced settings, Form factors**, add **Android Auto** (shows "Android for Cars" in older consoles) and accept the terms. This is what triggers the car review. Do it with the first closed-test release so the review runs during the 14 days.
3. **Declare the app type** when asked: media app, no templates.
4. **Test instructions for the car review team**: put a demo server URL and a read-only account with 2 or 3 public-domain books in App content, App access (the reviewers must be able to sign in without your server), and say the sign-in happens on the phone. Without this the review fails with "could not test".
5. **Screenshots**: Auto screenshots are optional; if provided they come from the DHU (16:9, at least 1280 x 720).
6. **Wait.** The review is separate from the normal one (it can take days; the plan assumed about a week). The result comes by email and in Play Console, Release, "Android for Cars" section. A rejected car review blocks only the Android Auto form factor, not the phone release.

## 3. What the review tests (media app quality, the usual failure causes)

| Area | What Oriel must pass | Notes |
|---|---|---|
| Launch | Tile appears in Auto, opens to the browse tabs or resumes playback within a few seconds | cold start: `LibraryCallback` serves the snapshot before Qt is up. First run, signed out: the car shows the sign-in message, not a blank list |
| Browse | At most 4 tabs, lists readable, back works, each level loads | tabs: Continue Listening, Recently Added, Library, Downloads |
| Playback | Play, pause, next, previous, seek, and the state is correct on the car screen. Audio focus handled (pause on a call or navigation prompt, duck for navigation) | Media3 `handleAudioFocus` is on; speech content type |
| Metadata | Title, author, cover, duration, and progress show | chapter title, author, book title |
| Offline | Behaviour with no connection is a clear message, downloaded books still play | tested headless on a phone |
| Voice | "OK Google, play X on Oriel" and "play an audiobook" | **YOU** (real car or DHU with the Assistant) |
| Driver distraction | No text entry, no videos, no more than the allowed list depth, custom buttons labelled short | labels are short on purpose |
| Disconnect and reconnect | Playback continues on the phone when the car disconnects, and the car resumes the session on reconnect | checklist |
| Stability | No crash in 30 minutes of mixed use on the DHU | **YOU** |

## 4. Tests to run and keep as evidence

1. Desktop Head Unit pass through all of `docs/mobile/auto-checklist.md` (rows marked YOU). Save two screenshots and the log.
2. A real car or a wireless head unit once, with the **Unknown sources** developer setting **off**, using the build installed from the Play closed test (a sideloaded debug build does not behave like the Play build in Auto).
3. `adb shell dumpsys media_session` while playing in the car shows the session, the five custom actions and the queue.
4. A cold start from the car with the phone locked and the app swiped away.

## 5. Open questions

- Whether Google accepts a **closed** track for the car review or asks for an open or production release (the owner will see it in Play Console; the requirement has varied).
- Android Automotive OS (cars with Google built in, no phone) is **not** in scope and not declared.
- Android 17 local-network permission: not needed for the media app. Cast (C2) will need it.
