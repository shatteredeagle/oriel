<!-- SPDX-License-Identifier: MIT -->
# Oriel: Chromecast support, design

See also `docs/speaker-casting-design.md`: extends this design to Sonos, UPnP/DLNA speakers and (not recommended) AirPlay through a shared `RendererProtocol` layer; its section 3.7 lists the changes to this document.

Status (2026-12-30): C1 core and C2 (Android) are implemented in `src/cast/` and wired through `OrielCore`, the IPC `cast` object and the phone UI (`CastSheet.qml`, the Cast button in Now Playing). The desktop UI, desktop discovery (QMdnsEngine) and C3 are not done. Everything is verified against a fake receiver in ctest (`tests/cast/`) built from the C0 spike's observations, and nothing has run against a real device yet: that is the maintainer checklist in section 6.7. Decisions taken in the implementation: the device volume is only changed when the user moves the slider (never on connect), and mute only when it changes; no cover is sent to the device; the `NEARBY_WIFI_DEVICES` and Android 17 local-network permission flow is not implemented (only the normal multicast and Wi-Fi state permissions), so a refused discovery leaves "add by IP" working; speed is clamped to 2.0 and dropped to 1.0 when the device does not change its rate; a book played from a download is refused with a message. Original status: design only, written 2026-12-18. It extends `docs/mobile/android-design.md` (sections 5, 7, 15, 16) and `docs/mobile/ipc-protocol.md`. Effort is in focused-agent-days (one agent, one full day, no waiting on hardware), judged, not measured. Not legal advice.

How to read this: every claim about Google's docs or the Audiobookshelf (ABS) server is marked **verified** (read on 2026-12-18, source named in section 8), **from memory** (I know it from community material and it must be checked in C0), or **unverified**. The Google doc pages I fetched show no publication date; "fetched 2026-12-18" is the only date I can give.

## Summary

1. Casting means: the phone or desktop stays the remote control and the brain; the Chromecast fetches the audio from ABS itself. `PlayerController` stays the single brain. A new `CastAudioOutput : IAudioOutput` sends LOAD, PLAY, PAUSE and SEEK to the device and reports position back, so chapters, sleep timer, bookmarks and progress sync keep working without a second code path.
2. Audio URL: use ABS's own unauthenticated per-session URL, `/public/session/{sessionId}/track/{index}`. **Verified in ABS server source (v2.39.0, 2026-12-18):** it serves the file for as long as that playback session is open and needs no token. The long-lived token never reaches the Chromecast. This is the one recommendation I hold with high confidence.
3. Receiver: Google's Default Media Receiver (`CC1AD845`), no registration, no hosting. A Styled Media Receiver (registration, $5) is a later cosmetic step; a custom receiver is not needed.
4. One implementation for desktop and Android: our own small Cast v2 sender in Qt C++ (TLS on port 8009, a hand-written `CastMessage` codec, four namespaces). No usable C++ library exists (section 5), so it is about 1,500 lines. Android then needs no Google Play services, so the APK stays distributable without GMS.
5. Android keeps Media3 as it is: ExoPlayer and `BookPlayer` stay, the Cast route is a second output behind the same `IAudioOutput`. The lock screen, notification and Android Auto already mirror `PlayerController` state, so they show and control the cast session for free. Media3's `CastPlayer` is the alternative (section 4.4); I do not recommend it as the primary path.
6. Discovery: `_googlecast._tcp` over mDNS. Desktop uses the vendored MIT library QMdnsEngine plus "add by IP"; Android uses `NsdManager` through JNI. Casting lives in the core (`OrielCore`); the UI only lists devices and sends commands over the existing IPC.
7. Small, additive changes to shared code: two optional signals on `IAudioOutput` (the receiver can be paused by someone else, or disappear), one `PlayerController::rebindOutput()`, a `publicUrl` on `AudioTrack`, speed clamped to 0.5 to 2.0 while casting.
8. Not included: gapless queue playback (v1 has a short gap at a file boundary of multi-file books), covers on the TV when the token is not short-lived, transcoded HLS (needs CORS that ABS does not send by default), ebooks, video, Home routines.
9. Biggest risks: the Cast protocol is undocumented for third-party senders (Google can change firmware), ABS servers behind an SSO proxy block the public URL, and no agent has a real device. Hence C0 is a spike against a real device before any commitment.
10. Total about 30 to 45 focused-agent-days for C0 to C3; desktop is usable after C1 (about 18 to 26 days in).

## Milestones

| # | Milestone | Days | Exit criterion |
|---|---|---|---|
| C0 | Spike: protocol client plus fake receiver | 3-4 | A throwaway CLI discovers a real device, launches `CC1AD845`, loads a `/public/session/...` m4b and an mp3, seeks, sets rate, reads status; the open questions in section 7.1 are answered with evidence. Without a real device the CLI only passes against the fake receiver, and that is reported as "not proven" |
| C1 | Desktop casting (Linux, macOS, Windows) | 16-23 | `CastAudioOutput`, discovery, `RoutingAudioOutput`, IPC object `cast`, device picker in Now Playing, fake-receiver tests in ctest, handoff both ways, correct listened time. Maintainer real-device checklist (section 6.7) passes on Linux |
| C2 | Android casting | 8-12 | Same core code in `:core`; `NsdManager` discovery; permission flow in the UI process; screen-off casting for an hour; swipe-away keeps casting; lock screen, notification and Auto controls drive the Chromecast |
| C3 | Polish | 4-7 | Optional queue with preload for multi-file books, Styled Media Receiver (cover and branding), cover handling, error texts, speaker groups checked on a real group |
| | Total | 31-46 | |

Not on the critical path of Android A0 to A7: C2 needs A2 (headless service) and A4 (phone UI) done. C0 and C1 can run in parallel with any Android milestone because they touch desktop and shared audio code only.

## 1. Product scope

**What casting an audiobook means.** The user opens the book they are playing (or any book), taps a cast button in Now Playing, picks a device, and the audio moves to that device. The phone or desktop stays the remote.

In scope for v1:

- Cast the audio of the book that is playing or about to play. The book's cover and title go to the TV or display only where that is safe (section 2.4).
- Pause, play, seek by the scrubber, 30 s skips, next and previous chapter, chapter list jump. All of these are `PlayerController` calls that end up as a SEEK on the receiver, because the receiver only knows one big file (or one file at a time) and no chapters. Chapters stay an Oriel concept.
- Speed, between 0.5 and 2.0 while casting. The receiver-side limit is not documented for the Default Media Receiver (section 3.3). Media3's `RemoteCastPlayer` itself declares `MIN_SPEED_SUPPORTED = 0.5f` and `MAX_SPEED_SUPPORTED = 2.0f` (**verified**, fetched 2026-12-18), which is the best evidence I have for the receiver's range. Oriel's local range is 0.5 to 3.0; casting clamps and the UI shows the clamp.
- Sleep timer (minutes and end of chapter): runs in `PlayerController`, ends with a PAUSE command. No volume fade while casting (section 6.4).
- Bookmarks: unchanged, they are taken at `PlayerController::positionSec()`.
- Progress sync with correct listened time: unchanged ABS session, unchanged cadence. Section 6.1 explains why this works.
- Handoff in both directions, local to cast and cast to local, at the exact position, keeping the play or pause state and the speed.
- Speaker groups: a Cast group appears as one device in discovery, as far as I remember (**from memory**). Oriel treats it as any device; multi-room sync is Google's job. No own multi-room feature, no casting to several devices at once, no stereo-pair logic. Checked on a real group in C3.
- Volume: the volume slider controls the receiver's volume while casting.

Out of scope, and why:

- Ebook casting (the reader is a screen and a TTS feature; nothing to cast).
- Video, photos, screen mirroring.
- Google Home routines, Assistant "play my book on the kitchen speaker", and Android Auto casting: Auto already plays the book through `PlaybackService`; sending the audio from the car to a Chromecast has no real use case.
- Casting a book that exists only as a local download while the server is unreachable: the Chromecast fetches from the server, so the server must be reachable from the Chromecast. Local files are not served.
- Casting over the internet or a VPN that the Chromecast is not on.
- Transcoding HLS (section 2.3).

## 2. How a Chromecast gets audio

### 2.1 The device fetches the URL itself

A Cast receiver is a small browser. The sender (Oriel) tells it "load this URL"; the receiver downloads and decodes it. The audio never goes through the phone. Consequences for ABS:

1. The ABS server URL must be reachable from the Chromecast, not only from the phone. Same Wi-Fi and a LAN or public address works. A server that is reachable only through a VPN on the phone, or on `localhost` (desktop on the same machine as ABS), does not.
2. The Chromecast cannot send a header. It sends a plain GET with `Range`. So the URL itself must authorise the request.
3. Whatever is in the URL is visible to the device, its logs, Google's cloud features on the device (diagnostics) and anyone on the LAN who can sniff plain HTTP. This is the privacy point of section 6.8.

Cast devices may also ignore the DHCP DNS server and use fixed public DNS; I remember this for some models (**from memory**, community reports). If true, a hostname that only resolves on a local DNS server (a Pi-hole or a split-horizon `abs.lan`) fails on the Chromecast while the phone is fine. The mitigation is cheap: if the server host is not an IP literal and the user hits "could not load", the error text suggests the server's LAN IP. C0 tests this with the maintainer's real setup.

### 2.2 The token problem and the options

Today `AbsClient::resolveMediaUrl` appends `?token=<token>` to track URLs (`src/api/abs_client.cpp`, lines 61 to 80). `docs/api-notes.md` records that this works live (206 with `?token=`). On the desktop, those URLs go to Qt Multimedia. On Android they never leave the process (ExoPlayer uses an `Authorization` header, `android-design.md` section 5.1). For a Chromecast they would leave the process and sit in a device that we do not control. What exactly is in that token depends on the server:

- ABS 2.26 and later issues short-lived access tokens with a refresh token. **Verified in ABS source (`TokenManager.js`, 2026-12-18):** access token expiry defaults to 1 hour (`ACCESS_TOKEN_EXPIRY`), refresh token 30 days. Oriel already handles that (`AbsClient::tokenRefreshed`).
- The test server in `docs/api-notes.md` also still accepts the legacy token with no expiry, and API keys never expire.

Options, compared:

| Option | Token in Chromecast URL | Works for 10 h books | Extra code | Verdict |
|---|---|---|---|---|
| A. `?token=` as today | Yes, possibly never-expiring | Only with legacy tokens; an access token dies after 1 h and the receiver's next range request returns 401 | None | Rejected: leaks the account credential, and breaks after 1 h for new servers |
| B. Core runs a small HTTP proxy that adds the header | No (the URL is `http://<phone>:port/...`) | Yes | A listening socket on every platform | Rejected: an inbound listener triggers firewall prompts on Windows and macOS, needs a LAN-reachable port on Android, and the whole book streams through the phone and drains its battery. It also defeats the point of casting |
| C. Custom receiver that sets headers | No | Yes | Receiver hosting, registration, a custom receiver web app, its own failure modes | Rejected for audio: it solves a problem that option D removes. (Whether a custom receiver can add headers to a progressive file request is unverified; I did not read the receiver request-handler docs.) |
| **D. ABS public session URL** `GET /public/session/{sessionId}/track/{index}` | **No token. The URL holds a session id** | **Yes, as long as the session stays open (Oriel keeps it open: it syncs it every 15 s)** | A URL builder, plus rebinding after a session reopen | **Recommended** |

Evidence for D (**verified**, ABS server source `server/controllers/SessionController.js`, `server/routers/PublicRouter.js` and `server/Server.js`, version 2.39.0 which is also the live test server; read through `gh api` on 2026-12-18):

- `router.use('/public', publicRouter)` is mounted without the auth middleware that `/api` has.
- `getTrack` looks the session up by id, finds the audio track by index, sets the MIME type from the file extension (the source comments that Express does not know `.m4b`, so ABS does), and calls `res.sendFile(path)`. `sendFile` handles `Range`, which the receiver needs for seeking. With an X-Accel proxy configuration it answers 204 with `X-Accel-Redirect`, which a reverse proxy then serves.
- The doc comment says: "While a session is open, this endpoint can be used to stream the audio track."
- It does not check a user or token. The security is that the session id is unguessable. I did not read how ABS generates the id (I believe a UUIDv4; **unverified**).

What this changes in Oriel's own words: the previous `docs/api-notes.md` said the `/public/session/{id}/track/{n}` form was "handled by the same code but UNVERIFIED". The source now confirms the route exists. C0 must still hit it live (an ABS version older than whichever introduced it will 404; the code comment about "android v0.10.0-beta" suggests it is old).

Residual exposure of D: someone who learns the URL can read that one book's audio until the session closes. They cannot list, delete, or touch anything else, and they cannot use the account. That is a large reduction from the account token and I accept it. We close the session when casting ends, as today.

Cover art is a separate case. The cover endpoint needs a token (`/api/items/{id}/cover`), and there is no public cover path for a normal session (the share routes `/public/share/{slug}/cover` exist but need a share link). Recommendation: send the cover to the receiver only when the token is a short-lived access token (it has an `exp` claim, so at worst it is valid for the rest of its hour); with a legacy or API-key token, send no image. The Default Media Receiver then shows the title and a generic screen. Section 3 notes that a Styled receiver would not change this.

### 2.3 Direct play, transcoding and HLS

`AbsClient` always asks ABS for `forceDirectPlay: true` (`docs/api-notes.md`), so a session is a list of plain files and `getTrack` serves the file as is. For casting this is also the right default.

Formats, against Google's "Supported media for Google Cast" page (**verified**, fetched 2026-12-18):

- Containers listed: MP2T, MP3, MP4, OGG, WAV, WebM. Audio codecs listed for Chromecast Audio, Google Home and Google Home Mini: FLAC (up to 96 kHz, 24 bit), HE-AAC, LC-AAC, MP3, Opus, Vorbis, WAV (LPCM), WebM. The page does not mention `.m4b` or the Default Media Receiver. `.m4b` is MPEG-4 audio with AAC; its closest entry is M4A. We send `audio/mp4` as `contentType` for `.m4b` and `.m4a` (the container is the same as M4A; that is **from memory**, to be checked in C0 with a real m4b).
- A 10-hour m4b in one file is fine for progressive download and seek if the file has its index (`moov`) at the start or is range-readable; ABS serves ranges. Whether the receiver preloads the whole file before playing is **unverified**; C0 times the first sound on a 600 MB m4b.
- Opus in `.opus` or `.ogg`: listed for the audio-only devices. For Chromecast with Google TV and TVs I do not know (**unverified**).
- Anything else (WMA, AC-3 in an audiobook, old ALAC files): the receiver returns a LOAD error and `CastAudioOutput` surfaces "this device cannot play this file format". No automatic transcoding in v1.

HLS and ABS transcode sessions: the HLS router is `/hls` (**verified**, `Server.js`). Adaptive streaming on a Cast receiver needs CORS on the media server; Google's media page says "for adaptive bitrate protocols, you must implement CORS" (**verified**). ABS sends CORS headers only when `ALLOW_CORS=1`, in dev mode, for the ebook and cover paths, or when `allowedOrigins` is configured (**verified**, `Server.js`). So a transcoded cast would need a server setting that most users do not have, and its segment URLs would carry session authorisation we have not mapped. Decision: no HLS casting in v1. It is a candidate for "Later" if users ask, with the server-setting requirement written down.

Progressive files (our case) are not adaptive, so the CORS statement does not apply to them as far as the docs say. The community material I found also reports plain-HTTP LAN audio working on the Default Media Receiver (Home Assistant's Cast integration docs and forum threads, **community, unverified by Google**). C0 confirms both with a real device: plain `http://` LAN server, and `https://` with a publicly trusted certificate.

HTTPS: a receiver validates server certificates with its own trust store, which holds public CAs. A homelab CA or a self-signed certificate is not trusted, so a server that is only reachable at `https://abs.home.arpa` with a private CA cannot be cast to, on any receiver app. That mirrors the community reports about Emby and Home Assistant (**community**). Oriel's error text for a failed LOAD mentions it. No setting can work around this; the user needs a publicly trusted certificate or plain `http://` on the LAN. This is a real limit and the doc says so in Settings.

Mixed content does not apply: it is a browser-page concern (the web sender page), and a Default Media Receiver loading a media URL is not a mixed-content case as far as I can tell from the same community sources.

### 2.4 Chapters

ABS chapters are start and end times inside the whole book (`media.chapters`). `PlayerController` already maps them to a file and an offset (`trackIndexFor`, `chapterIndexFor`). The receiver sees files only, so there is nothing to do on the wire. The receiver's screen shows what we put in `MediaInfo.metadata`: title and artist at LOAD time. These are static. It cannot show the current chapter without a custom receiver (C3 option 2); v1 shows "Book title" and "Author".

## 3. Receiver options

### 3.1 The choices

| | Default Media Receiver | Styled Media Receiver | Custom Web Receiver |
|---|---|---|---|
| App id | built in, `CC1AD845` | issued at registration | issued at registration |
| Registration | none | Cast SDK Developer Console, one-time $5 fee | same |
| Hosting | none (Google hosts it) | none (Google hosts the player; you supply a CSS file) | you host an HTML5 app over TLS |
| UI | fixed, no customisation | CSS colours and branding | anything |
| Code | none | none | JavaScript on the receiver |

Source: Google Cast developer docs, "Web Receiver", "Register an app" (**verified**, fetched 2026-12-18). Facts from those pages: the Default Media Receiver is pre-built, "designed for streaming your audio and video content", and "you cannot customize any of the UI"; it needs no registration; the Styled Media Receiver is restyled with a CSS file; a Custom Web Receiver is an HTML5 app you host, needed for "custom business logic"; registration happens in the Cast SDK Developer Console at `cast.google.com/publish` and needs a "$5 developer account registration fee"; registered but unpublished apps only run on devices whose serial numbers you have added (the page says to add the serial, wait fifteen minutes, then restart the device).

The string `CC1AD845`: the docs I fetched name the constant (`CastMediaControlIntent.DEFAULT_MEDIA_RECEIVER_APPLICATION_ID` on Android, `chrome.cast.media.DEFAULT_MEDIA_RECEIVER_APP_ID` on web) but the page text does not print the value. `CC1AD845` is the value everyone uses and the one in the brief, **from memory**. C0 launches it with raw `LAUNCH` and checks `RECEIVER_STATUS` for the display name.

### 3.2 Recommendation

Default Media Receiver for v1, with high confidence: it needs nothing from the maintainer, works for every user and every fork, and our sender is ours. Reasons not to leave it:

- Styled Media Receiver (C3, optional): gives a dark Oriel-coloured screen with cover and title instead of the generic one. Costs $5 and a Google account tied to the app id; the app id is public, so forks can use it or register their own. Does not change the token story.
- Custom receiver: only worth it if we want chapter text, a progress display of our own, or custom messages. That means hosting a page and keeping a Web Receiver SDK app updated. Not recommended for a free app with no server of its own.

### 3.3 What the Default Media Receiver must do for us (things to verify in C0)

- LOAD with `currentTime` (start position), `autoplay`, and a `contentType`.
- SEEK, PAUSE, PLAY, STOP, GET_STATUS, and a status message that reports `currentTime`, `playerState`, `playbackRate`, and on IDLE an `idleReason` of `FINISHED` or `ERROR` (**from memory** from pychromecast and the CAF reference; to be confirmed).
- Playback rate: the web receiver reference has a request class `cast.framework.messages.SetPlaybackRateRequestData` with `playbackRate` (the absolute new rate, must be greater than 0) and `relativePlaybackRate` (**verified**, reference page fetched 2026-12-18). Whether the Default Media Receiver honours it, and the supported range, is **unverified**. If it does not, speed is shown as "not available while casting" and the speed control is disabled, not faked.
- Volume: receiver namespace `SET_VOLUME` (`level`, `muted`), **verified** in the community protocol write-up at `docs.rs/gcast` PROTOCOL.md, fetched 2026-12-18.
- Queue: whether the Default Media Receiver implements `QUEUE_LOAD` with `preloadTime` is **unverified**. If it does, C3 uses it for gapless multi-file books. If not, files change with a 1 to 3 s gap, which I judge acceptable for audiobooks.

## 4. Android design

### 4.1 Where things already are

From `android-design.md` sections 5 and 15: `PlaybackService` (Java, `MediaLibraryService`) lives in the `:core` process and hosts the headless C++ core (`OrielCore`). `PlayerController` talks to ExoPlayer through `Media3AudioOutput : IAudioOutput`; `BookPlayer` is the `SimpleBasePlayer` the `MediaSession` wraps and it mirrors `PlayerController` state, not ExoPlayer state. The UI process is a client over the IPC (`ipc-protocol.md`). Tokens live in the `:core` process. Android Auto is served from the service with no Activity.

### 4.2 The two ways to get a Cast route on Android

**Option 1: our own C++ sender in the core (recommended).** Same `CastAudioOutput` as the desktop. `Media3AudioOutput` stays the local output. A `RoutingAudioOutput` (section 5.5) in front of both decides which one is active.

**Option 2: Google's Cast framework through Media3 `CastPlayer`.** Documented (**verified**, "Getting started with CastPlayer", fetched 2026-12-18): artifact `androidx.media3:media3-cast` (the page shows 1.11.1 in its snippet), `Cast.getSingletonInstance(this).initialize()` in `Application.onCreate()` "on the main process and main thread", `CastPlayer.Builder(context).setLocalPlayer(exoPlayer).build()` inside a `MediaSessionService` or `MediaLibraryService`, a `MediaSession` wrapped around the `CastPlayer`, `MediaRouteButton` plus `MediaRouteButtonFactory` for UI, and on API 37 an Output Switcher integration that needs no Activity. `CastParams.Builder().setReceiverApplicationId(...)` sets a custom receiver; the default is the default receiver. The page also says the old manifest `OptionsProvider` still works but "isn't recommended because Cast SDK manifest options can include settings incompatible with Media3's built-in media session management". The underlying `RemoteCastPlayer` is `@UnstableApi` and its constants limit speed to 0.5 to 2.0 (**verified**, reference page).

### 4.3 Comparison

| Concern | Option 1: C++ `CastAudioOutput` | Option 2: Media3 `CastPlayer` |
|---|---|---|
| One brain | Yes. `PlayerController` decides everything; the output is dumb | No. `CastPlayer` becomes the `Player` the session wraps, but our `BookPlayer` (chapter windows, C++ state) already wraps C++ state. The two would both claim to be the player; `PlayerBridge` would have to swap ExoPlayer for `CastPlayer`, and Media3 would then own handoff, queue and position, not `PlayerController`. Listened-time accounting would depend on Media3's callbacks and its notion of state |
| Google Play services | Not needed | Required (the Cast SDK is a GMS library) |
| F-Droid and de-Googled phones | Same APK; casting works with no GMS | A GMS dependency is non-free; as far as I know F-Droid does not accept that (**unverified**). A flavour split or a runtime check is needed, and `CastContext` init must tolerate GMS being absent |
| Code shared with desktop | All of it | None; desktop still needs the C++ sender, so Cast logic exists twice |
| Tests | Desktop `ctest` with a fake receiver covers the code that runs on the phone | Needs a device or emulator with GMS and a receiver |
| Discovery and button | We build both: `NsdManager` plus a QML device sheet | `MediaRouter` and `MediaRouteButton` give discovery, button and a system output switcher for free |
| Permissions | We request the nearby-device permission ourselves | The Cast framework handles discovery; I could not find a Cast page that states what it asks for (**unverified**) |
| Multi-process | None special | `Cast.initialize()` is documented for "the main process"; the Cast context would have to live in `:core` (where playback lives) and not in the UI process. Whether that is supported is **unverified** and would need a spike |
| Effort | 8-12 days on Android after the desktop work, since the core is shared | Cheaper on the Android side alone (about 4 to 6 days) but the desktop cost is not reduced, so the total is higher |
| Risk | Our own implementation of an undocumented-for-third-parties protocol (section 7) | Google's supported path; breaks only if Google breaks it, and then breaks for everyone |

Recommendation: Option 1, with medium-high confidence. The decisive points are: one brain (the repo's central rule), one implementation for three desktops and Android, no GMS. The cost I accept is writing discovery and the picker ourselves, and relying on the protocol. If C0 shows that real receivers refuse unauthenticated senders (the `deviceauth` namespace, section 5.3), the fallback is Option 2 on Android only, behind `IAudioOutput` as `CastPlayerOutput`, and a GMS-free build simply has no cast on Android. The abstraction in 5.5 is the same either way, so the choice stays reversible for the price of C2.

### 4.4 How Option 1 sits in the service

- `CastAudioOutput` is created inside `OrielCore` (shared code, not Java) and wired through `RoutingAudioOutput`. In `OrielCore` the output given to `PlayerController` is today `o.output ? o.output : new QtAudioOutput(this)` (`src/app/oriel_core.cpp`, line 83). On Android `startCore` passes `createMedia3AudioOutput`; the new code wraps it: `new RoutingAudioOutput(local, cast)`.
- Process: the TLS connection to the device is a normal Qt socket in the `:core` process, which is the one that stays alive (foreground service). No new process, no new Java service.
- Foreground service: the Media3 service owns the notification while "playing". While casting, ExoPlayer is idle, but `BookPlayer` reports "playing" because `PlayerController::playing()` is true, and `MediaSessionService` decides foreground state from the session's player state. That should keep the service foreground, but it is **unverified**; C2's screen-off hour test is the proof.
- Audio focus: ExoPlayer is stopped on handoff, so it holds no focus. A phone call should pause the cast session, since the user is on the phone: `PlayerController` already handles interruptions through its media-session path (android-design 5.3); the pause then reaches the receiver as a command. Do not assume Google's Cast SDK does this for us, because we are not using it.
- Media notification and lock screen: unchanged, they mirror `PlayerController`. The notification does not show a cast route chip (that is a Media3 `CastPlayer` feature). The Now Playing screen shows "Casting to Kitchen speaker".
- Android Auto: nothing. Auto talks to `PlaybackService` and `BookPlayer`; a cast session is invisible to it except that the audio plays on the Chromecast. A user who connects a car and keeps casting will hear nothing in the car; the Auto "now playing" tile shows the book as playing. That is the same behaviour as any cast app. Starting a car session while casting is left as is: no automatic handoff to the car.
- `NsdManager` discovery: a small Java class `CastDiscovery` in `packaging/android/src/org/oriel/core/` that browses `_googlecast._tcp` and reports (id, friendly name, model, host, port) to C++ through JNI. Browsing is started only while the picker is open. Android NSD is the platform mDNS client; raw multicast sockets would also need the multicast lock and the right permission (**from memory**), so `NsdManager` is less code. The Android docs page on mDNS discovery was not fetched for this design; its details (resolve queue, `registerServiceInfoCallback` on newer API levels) are **unverified** and belong to C2.
- Permissions (**verified**, "Local network permission" and "Request permission to access nearby Wi-Fi devices" pages, search results of 2026-12-18; not read in full): apps targeting Android 13 or higher that manage Wi-Fi connections should request `NEARBY_WIFI_DEVICES`; for mDNS discovery the page recommends a system picker (`DiscoveryRequest#FLAG_SHOW_PICKER`) that does not need the broad permission; and Android 17 makes local-network protection mandatory for apps targeting 37 or higher, introducing `ACCESS_LOCAL_NETWORK` in place of the temporary use of `NEARBY_WIFI_DEVICES`. Our app targets whatever A7 decides, and the C2 task is to read the full pages and decide: which permission, requested in the UI process (the service has no Activity and cannot show a dialog), granted per app so the `:core` process can use it, requested the first time the user taps the cast button, with an explanation sheet, and with a clear "casting is off, grant nearby devices" state if denied. A system picker as the only discovery path would not give us the device list we show in QML, so the picker is not the first choice, but is the fallback if the permission request turns out to be unacceptable.
- Cast button: a QML button in `mobile/NowPlayingSheet.qml` (A4) that opens `CastSheet.qml`, a bottom sheet listing devices. It is the same QML component as the desktop popover (section 5.6), fed by the same IPC object.
- Google Play services absent: nothing to degrade. Casting needs only Wi-Fi and a Chromecast. If NSD or the permission is unavailable, the button shows "Casting unavailable" and the app is otherwise unchanged.
- App signing, F-Droid, Play: no GMS dependency, no new SDK, no change to the licence notices except Qt TLS (already needed for https).

## 5. Desktop design (Linux, macOS, Windows)

### 5.1 What is there

No Google SDK exists for native desktop senders: the Cast developer overview lists Android, iOS and Cast-supported web platforms such as Chrome as sender platforms, and mentions no native desktop SDK (**verified**, `developers.google.com/cast/docs/developers`, fetched 2026-12-18). Desktop casting by native apps (VLC, Home Assistant through PyChromecast, Kodi add-ons, `go-chromecast`) therefore uses the protocol directly. That is also what I propose.

### 5.2 Discovery

Qt has no mDNS client. The Cast service is `_googlecast._tcp.local` (**verified**, gcast PROTOCOL.md). A device answers with SRV and A records; the TXT record carries the friendly name (`fn`), model (`md`), device id (`id`) and more (**from memory**, TXT keys not documented on the page I fetched).

| Option | Licence | Platforms | Notes |
|---|---|---|---|
| **QMdnsEngine** (nitroshare/qmdnsengine) | MIT (**verified** via the GitHub API, 2026-12-18) | Pure Qt (QtNetwork UDP), all desktops | Last push 2025-09-06, latest release tag 0.2.1 (**verified**). Small, Qt-native, vendorable. Low activity but the job is small |
| Avahi (`libavahi-client`) | LGPL-2.1 (**from memory**) | Linux with a running `avahi-daemon` | Present on most distributions, absent on some minimal setups |
| Bonjour `dns_sd` | Apple system library | macOS yes, Windows only with Bonjour installed | Windows 10 and later also have native DNS-SD in `dnsapi` (`DnsServiceBrowse`, **from memory**, minimum build not checked) |
| Own tiny mDNS client | MIT (ours) | all | A PTR question to 224.0.0.251:5353 and a parser for PTR, SRV, TXT, A, AAAA: about 400 lines. Most work is edge cases (interfaces, IPv6, truncation) |

Recommendation: QMdnsEngine, vendored under `third_party/` behind an `ICastDiscovery` interface, so that Android's `NsdManager` implements the same interface and tests use a fake. A "Add device by IP" box in the picker is part of v1: multicast does not cross VLANs and many routers filter it, and a typed IP skips discovery completely. Fall back to our own client only if QMdnsEngine misbehaves on Windows (VPN adapters and multiple interfaces are the classic trouble; C1 tests this).

Discovery runs only while the picker is open and for 30 s after, like the Cast SDK, which also discovers only "when the Cast dialog is open or the app enters the foreground" (**verified**, Android sender docs). A device remembered from the last session is retried directly by host and port at app start without mDNS.

### 5.3 The protocol

Everything in this section except the framing and the namespaces is **from memory** of the community protocol write-ups (the `gcast` PROTOCOL.md page I fetched covers framing, TLS, namespaces, ids, CONNECT, LAUNCH and GET_STATUS only). C0 is the time to confirm each point by reading the PyChromecast source and by running against a device.

1. TCP to the device on port 8009 and TLS on top. The device presents a self-signed or device-CA certificate; the client must accept it explicitly (**verified**, same page). With `QSslSocket` this is `setPeerVerifyMode(QSslSocket::VerifyNone)` plus ignoring the expected errors. The risk of not verifying a LAN device certificate is that an attacker on the LAN could impersonate the Chromecast and receive our URL, and that URL is the unauthenticated session URL, not a credential. Accepted.
2. Framing: 4 byte big-endian length, then a protobuf `CastMessage` (**verified**).
3. `CastMessage` fields (**from memory**, to be checked against openscreen's `cast_channel.proto`): `protocol_version` (CASTV2_1_0 = 0), `source_id`, `destination_id`, `namespace`, `payload_type` (STRING = 0, BINARY = 1), `payload_utf8`, `payload_binary`. Six fields. We write the codec by hand: a varint writer, a length-delimited writer, and a reader that skips unknown fields. About 100 lines, no libprotobuf dependency, no extra licence row.
4. Namespaces (**verified**): `urn:x-cast:com.google.cast.tp.connection` (`CONNECT`, `CLOSE`), `...tp.heartbeat` (`PING`, `PONG`), `...receiver` (`GET_STATUS`, `RECEIVER_STATUS`, `LAUNCH`, `STOP`, `SET_VOLUME`), `...tp.deviceauth` (client initiated). Plus `urn:x-cast:com.google.cast.media` for `LOAD`, `PLAY`, `PAUSE`, `SEEK`, `STOP`, `GET_STATUS`, `MEDIA_STATUS` (**from memory**).
5. Ids: `sender-0` for us, `receiver-0` for the device's platform receiver (**verified**), and the `transportId` of the launched app for media messages (**from memory**; `RECEIVER_STATUS` carries it).
6. Sequence: CONNECT to `receiver-0`; start PING every 5 s and answer PINGs (the page says the device drops the connection after "more than a few seconds" without one, **verified**; the interval is **from memory**); `LAUNCH` with `appId` `CC1AD845`; wait for a `RECEIVER_STATUS` that lists the app with a `transportId`; CONNECT to that transport id; send `LOAD` on the media namespace; read `MEDIA_STATUS`.
7. Device authentication (`deviceauth`) is a challenge the sender may start to prove the device is genuine. We do not start it. PyChromecast and VLC work without it as I remember them (**from memory**). If a firmware requires it in future, our sender breaks; that risk is named in section 7.2.

### 5.4 Implement in Qt or use a library

Candidates, licences and state checked 2026-12-18 with the GitHub API unless stated:

| Library | Language | Licence | State | Verdict |
|---|---|---|---|---|
| Open Screen libcast (`chromium.googlesource.com/openscreen`, `cast/`) | C++ | BSD-style Chromium licence (**verified**: the repository `LICENSE` file begins with the Chromium Authors copyright and BSD-style redistribution wording (I did not read the clause count), and the `BUILD.gn` headers say BSD-style) | Actively rolled by an autoroller; its README calls it "an open source implementation of the Cast protocols" with a sender (`sender/public`) and a receiver; the architecture doc says the host must supply the platform layer (sockets, task runner, discovery) | Compatible with MIT plus LGPL, but built with GN and Chromium's `//third_party` layout, not CMake; pulling it in is a heavier job than writing the sender. Its value is as the reference for the exact protocol and for `cast_channel.proto` |
| PyChromecast | Python | MIT | Pushed 2026-12-15, ~2,700 stars, the reference most people use | Not linkable. Best protocol reference; its code is the oracle in C0 |
| node-castv2 | JavaScript | MIT | Last push 2022-07 | Reference only |
| go-chromecast | Go | Apache-2.0 | Pushed 2026-11-14 | Reference only |
| castr (rundgong, forks) | C++ with protobuf and Avahi | licence not shown by the API | Last push 2021 | Rejected: stale, licence unknown |
| Rust crates (`rust-cast`, `cast-sender`) | Rust | not checked | not checked | Reference only |

No maintained C++ sender library with a CMake build and a clear MIT or LGPL-compatible licence turned up. Recommendation: write our own as `src/cast/`, small and tested against a fake receiver and PyChromecast's behaviour. Estimate: codec 1 day, TLS channel and heartbeat 1 to 2, session state machine (connect, launch, load, status, reconnect) 2 to 3. That is the C1 protocol line in the milestone table.

Licence rows: the new dependencies are QMdnsEngine (MIT, goes into `THIRD-PARTY-NOTICES.md` and `LICENSES/` per `docs/licensing.md` rule 3) and nothing else; TLS comes through Qt's `QSslSocket`, which is already part of QtNetwork (on Android the OpenSSL libraries planned in `android-design.md` section 7 cover it).

### 5.5 Classes

All in `src/cast/` (new CMake library `abp_cast`, linked by the core and the Android service; the core target already builds on desktop):

- `CastMessageCodec` (encode and decode `CastMessage`).
- `CastChannel` (QSslSocket, framing, heartbeat, reconnect, namespaces; knows nothing about media).
- `CastSession` (the state machine: Disconnected, Connecting, LaunchingApp, Ready, Loading, plus the media state; emits `statusChanged`, `mediaStatus`, `sessionLost`).
- `ICastDiscovery` with `MdnsCastDiscovery` (QMdnsEngine; desktop) and `AndroidCastDiscovery` (JNI, C2) and `FakeCastDiscovery` for tests; a `CastDevice` struct (id, name, model, host, port).
- `CastAudioOutput : IAudioOutput` (maps the ten methods onto `CastSession`).
- `RoutingAudioOutput : IAudioOutput` (holds the local output and the cast output, forwards to the active one, relays the active one's signals, and switches on command).
- `CastController` (QObject in `OrielCore`; owns discovery, session, the two outputs; the surface that `CoreServer` mirrors; section 5.6).

The `IAudioOutput` mapping:

| `IAudioOutput` | Cast |
|---|---|
| `setSource(url, startMs)` | `LOAD` with `autoplay:false`, `currentTime = startMs/1000`, `contentType` from `AudioTrack::mime`, metadata title and author. The url handed in is the one `PlayerController` has today (`session_.tracks[idx].url`, which carries the token); `CastAudioOutput` replaces it with `AudioTrack::publicUrl` through a mapper (below) and refuses a URL it cannot map, so a token can never be sent to a device by mistake |
| `preload(url)` | v1: no-op (the controller still calls it; the next `setSource` happens on `finished()`). C3: `QUEUE_INSERT` with preload time if the receiver supports queues |
| `play()`, `pause()`, `stop()` | `PLAY`, `PAUSE`, `STOP` on the media namespace (and `STOP` on the receiver namespace with the `sessionId` to close the app when a route ends) |
| `seek(ms)` | `SEEK` with `currentTime` |
| `setRate(r)` | rate message (section 3.3), clamped 0.5 to 2.0, silently ignored with a one-time "speed not supported by this device" if the receiver lacks it |
| `setVolume(v)`, `setMuted(m)` | receiver `SET_VOLUME`; see 6.4 for what `v` means |
| `positionMs()` | the interpolated receiver position (6.1) |
| `positionChanged`, `finished`, `bufferingChanged`, `errorOccurred` | from `MEDIA_STATUS`: position 4 Hz from the interpolator, `finished` on IDLE with `FINISHED`, `bufferingChanged` on state BUFFERING, `errorOccurred` on IDLE with `ERROR` or a `LOAD_FAILED` (text sanitised by the caller as today) |

The mapper for URLs: `AudioTrack` (`src/api/types.h`) gets `QUrl publicUrl` (no token). `AbsClient`, which already builds `tracks[].url` in `resolveMediaUrl` from the play response, fills it as `<server>/public/session/<sessionId>/track/<index>` (keeping a reverse-proxy path prefix, like `resolveMediaUrl` does). `OrielCore` gives `CastAudioOutput` a function from a track `url` to its `publicUrl`, built from the same `PlayerController` session. It does not decide what it sees; it only maps.

Two small additions to `IAudioOutput` (`src/audio/audiooutput.h`), both optional, never emitted by `QtAudioOutput`, `Media3AudioOutput` or the test fake, so nothing existing changes:

- `void playStateChangedExternally(bool playing)`: the receiver was paused or resumed by someone else (the Google Home app, a TV remote, a voice command) or stopped by another app taking over. `PlayerController` handles it like a pause or play it did not initiate: `accrue()`, `setPlaying`, sync. Without it the controller believes it is playing and accrues listening time that did not happen (the one accounting bug this feature could cause).
- `void routeLost(qint64 lastPositionMs)`: the session dropped (device off, Wi-Fi gone, another sender took the device). `RoutingAudioOutput` switches back to the local output, paused, at that position, and tells the user.

`PlayerController` also gets `rebindOutput()`: replay `loadTrack(trackIdx_, positionInTrack)` and, if `wantPlay_`, `play()`, on whatever the active output now is. `RoutingAudioOutput` triggers it after a route change, and `AbsClient` triggers it after a session reopen (the session id, and so the public URL, changed).

### 5.6 UI and the headless core

Casting is hosted in the core (`OrielCore`, `CastController`), exactly where `PlayerController` is, so that it works in the single-process desktop app, with `oriel --core` plus `oriel --remote`, and on Android in `:core`. The UI never touches a socket.

IPC (`docs/mobile/ipc-protocol.md`): a new object `cast`, additive, so `kProtocol` does not change (the protocol document says that adding an optional field or message type needs no bump):

- Properties of `cast`: `available` (the platform can cast), `state` (`idle`, `discovering`, `connecting`, `connected`), `deviceName`, `deviceId`, `error`. Model `devices` (id, name, model, host). Properties on `player` stay as they are, plus `castDevice` (name or empty) for the Now Playing label.
- Commands (whitelist addition): `cast.startDiscovery`, `cast.stopDiscovery`, `cast.connect(id)`, `cast.connectHost(host, port)`, `cast.disconnect`.
- `player.positionSec` is unchanged and comes from the interpolated receiver position.
- `RemoteCast` proxy in `src/app/remote/` next to `RemotePlayer`; in-process, `CastController` is registered directly. Contract tests extend `tests/remote/tst_remote.cpp`.

UI: a Cast button in the Now Playing bar (desktop) and `NowPlayingSheet.qml` (phone) opens `CastPopover.qml` (desktop) or `CastSheet.qml` (phone) with "This device" first, then the devices. Both are the same list component. Selecting a device connects and hands off; selecting "This device" disconnects and hands back. The button shows the connected state; "Casting to Living room" replaces the chapter subtitle area; speed above 2.0 is disabled while casting. No new screens.

Quit behaviour (decision 4): quitting Oriel on the desktop stops casting (STOP on the receiver, final sync, close the session). If we left it playing, the session would close and the public URL would stop working at the receiver's next range request or file change, so the receiver would die in a confusing way. On Android the service keeps the session, so swipe-away keeps casting (same as it keeps playing).

## 6. Cross-cutting

### 6.1 Position, listened time and sync while casting

`PlayerController` takes the position from the output (`onOutputPosition`) and the listened time from its own wall clock (`accrue()`: `listenedSec_ += dt` while `wantPlay_ && !buffering_`, clamped to 5 s per call). ABS wants `timeListened` as wall-clock time spent playing, not scaled by speed (`playercontroller.h` header comment, `docs/api-notes.md`). While casting the receiver plays at wall-clock pace at the chosen rate, so the same formula is right as long as the controller's idea of "playing" and "buffering" matches the receiver's. That is exactly what the two new signals and `bufferingChanged` ensure. No change to `accrue()` or `sync()`.

Position source: the receiver pushes `MEDIA_STATUS` on state changes and, I expect, periodically (**unverified**, to be measured in C0). `CastAudioOutput` keeps the last status `currentTime` and its arrival time, and answers `positionMs()` as `lastTime + (now - arrival) * rate` while the state is PLAYING, so the 4 Hz tick has no jitter and no polling is required for smoothness. A `GET_STATUS` every 5 s is the drift check; if the interpolation and a fresh status differ by more than 1.5 s, the fresh value wins and the next position event is a correction (not a `seeked`). The `Date`-header skew logic in `AbsClient` is unrelated.

Buffering: receiver state BUFFERING sets `bufferingChanged(true)`; the controller stops accruing, as it does today for local buffering.

Seek commands: `PlayerController::seek` already sets position, then `sync(false)`. The cast output sends SEEK; until the next status confirms the new time, the output reports the requested position (otherwise the scrubber jumps back for 200 ms).

### 6.2 Disconnects

- Wi-Fi loss, device power-off, another sender takes the device: `CastChannel` notices a missed heartbeat or a closed socket and `CastSession` tries to reconnect for 10 s with a backoff. If the receiver app is still running with the same session, reconnect and `GET_STATUS`; no reload. If not, `routeLost(lastPosMs)` fires and `RoutingAudioOutput` returns to the local output, paused, at the last known position. We do not start local playback on our own: sound suddenly coming out of the phone is a bad surprise at night. The user sees "Lost the connection to Living room; paused on this phone" and a Play button.
- The final position is the interpolated one at the moment of loss. A final sync is sent through the normal `PlayerController::pause`/`sync` path, so the server has it.
- Our own app crashes while casting: the receiver keeps playing until the session ends. The ABS session stays open until ABS times it out (I did not find an inactivity timeout in the code I read, **unverified**). Nothing syncs meanwhile; on next start the app shows the server progress as of the last sync (15 s granularity). No special handling.

### 6.3 401, token refresh and session reopen

- Audio requests from the receiver use no token (decision D), so token expiry cannot interrupt playback.
- Syncs use `AbsClient`, which already refreshes on 401 (`POST /auth/refresh`) and retries.
- If the server forgets the session (restart, or `startSession` closing "any sessions already open for user and device", which I read in `PlaybackSessionManager.startSession`): the sync returns 404, `AbsClient` reopens a session (android-design section 8), the new session has a new id, the public URLs change, `PlayerController` calls `rebindOutput()` and `CastAudioOutput` re-LOADs at the current position. Audible effect: a 1 to 3 s break. Without this rebind the receiver would hit a 404 at its next range request. A test covers it.
- A second player on the same device id would close the cast session through ABS's "close sessions for user and device" rule. We use one device id per installation, so only a second Oriel on the same install can trigger that; not a concern.

### 6.4 Sleep timer, volume and speed

- Sleep timer: `PlayerController` runs it from `tick()` (QTimer, 250 ms). When it fires it calls `pause()`, which sends PAUSE. "End of chapter" works from the interpolated position; command latency on a LAN is well under a second, and a bare overshoot of that size is acceptable for sleep use.
- Fade: today the output gain is `fade * curve(volume)` (`PlayerController::applyOutputGain`). On a Cast device that number would set the device's master volume, so a 5 s sleep fade would leave the speaker quiet afterwards, and the user's volume slider would mean something different. Decision: while the cast output is active, `PlayerController` sends no fade and the volume slider writes the device's volume directly (linear, no log curve, because the device already shapes it). Concretely `RoutingAudioOutput::setVolume` passes the user volume to the cast side and ignores the fade product; this needs `PlayerController` to hand the output both numbers, which is an interface question for C1 (a new virtual `setFade(double)` with a default that multiplies, overridden in `CastAudioOutput` to do nothing). The sleep timer therefore ends with a plain pause, no fade, while casting. Stated in Settings.
- Speed: 0.5 to 2.0, section 3.3.
- Mute: device mute.

### 6.5 Multi-file books and gapless

Many ABS books are several files, one per track, and `PlayerController` already handles that with `preload` and `finished`. v1 on cast: at the end of a file `finished()` fires, `PlayerController::onOutputFinished` loads the next file and plays it: one extra LOAD and a gap of whatever the receiver needs to start (about 1 to 3 s, to be measured; **unverified**). Single-file m4b books, the majority of audiobooks, have no gap. C3 tries a queue with a preload time (section 3.3), if the Default Media Receiver supports it.

### 6.6 LAN only

Documented constraints, also shown as text when the first LOAD fails: the Chromecast must be able to reach the server host at the URL that Oriel uses; plain `http://` or a publicly trusted `https://`; no `localhost`; no VPN-only server. `CastAudioOutput` refuses a loopback host with a precise message before sending LOAD ("the server address is only reachable from this computer"). For a server behind an SSO or auth proxy (forward-auth in front of `/public/`), the Chromecast cannot log in; the doc tells users to exempt `/public/session/` from the proxy's auth, which is safe because the route needs a session id, or to use the server's LAN address. This is a deployment note, not code.

### 6.7 Testing

No agent has a Chromecast, so the plan is:

1. Fake receiver (`tests/cast/fake_cast_receiver.h`): a `QSslServer` with a self-signed certificate (Qt 6.4 and later has it), speaking the four namespaces, with scripted behaviours: normal play with periodic status, status only on change, BUFFERING stretches, `LOAD_FAILED`, `ERROR` idle, pause from the "outside", a dropped socket, a heartbeat stall, a rate message ignored. A raw-socket assertion test checks that no `token=`, `Authorization` or the access token string appears in any frame on the wire (the same style as the IPC tests).
2. Unit tests: `CastMessageCodec` byte vectors; `CastSession` state machine; `CastAudioOutput` position interpolation with an injected clock (the controller already takes a clock, `PlayerController::Options::clock`); `RoutingAudioOutput` handoff; `PlayerController` + `CastAudioOutput` + `FakeCastReceiver` for: listened time with an external pause, a mid-book disconnect, a session reopen rebind, a sleep timer end-of-chapter, speed clamping. These run in `ctest` on a desktop with `tests/audio/fakes.h`-style fixtures, no GUI.
3. IPC contract: the `cast` object, the whitelist, and "no command carries a URL" (the UI cannot ask the core to cast an arbitrary URL).
4. Protocol conformance against PyChromecast: C0 (and optionally CI) runs a small PyChromecast script as the oracle against the fake receiver to make sure our fake and our client agree with the reference client's view of the protocol. This is optional; it needs Python in the test image.
5. Real device checklist for the maintainer (C0, C1, C2), each item a yes or no:
   - Discover the device in the picker within 5 s; "add by IP" works.
   - Cast an m4b; first sound within 5 s; position correct on the scrubber.
   - Pause, play, seek forward and back, 30 s skip, next and previous chapter.
   - Speed 1.25 and 1.5 audible and the chapter timeline still correct; check that 2.5 is blocked.
   - Sleep timer 1 minute: pauses.
   - Volume slider changes the device volume.
   - Hand back to this device at the exact position, and again to the cast device.
   - Turn the device off mid-book: Oriel pauses locally with a message and the server position is within 20 s of the truth.
   - Pause from another app (Google Home, the TV remote): Oriel shows paused, and listened time stops. Check the ABS session history shows the listened time.
   - A multi-file mp3 book: the file change gap length.
   - A speaker group.
   - ABS over plain `http://` on the LAN, over public `https://`, and with a private CA (expected failure with the right message).
   - Android only (C2): screen off for an hour, swipe away, a phone call, Android Auto connected.

### 6.8 Privacy, licensing, naming

- What the Cast device sees: the file URL (server host, session id, track index), the book title and author we put in the metadata, and the audio. Nothing else from the account. We never send the token (section 5.5 mapper rule, wire test). Cover URLs with a short-lived token are the single exception, and are off by default for tokens without an expiry.
- Google Cast SDK terms: the C++ path does not use the Cast SDK. The "Google Cast SDK Additional Developer Terms" grant a licence "to use the Google Cast SDK to develop interoperability between your application(s) and Google Cast Receivers"; whether a protocol-level sender is under those terms is a legal question I do not answer. For the badge and phrase "Google Cast" the terms apply only under the User Experience Guidelines, ask that apps be described as "Google Cast-enabled", forbid "Google Cast" in the app's title, and require the attribution "Google Cast is a trademark of Google LLC" in marketing that uses the name or badge (**verified** by search results quoting the terms page, fetched 2026-12-18; section numbers differ between mirrors and I did not verify them). Policy for Oriel, not legal advice: use the plain verb "Cast" and the device's own names in the UI, do not use the Cast badge or the word "Chromecast" in the app name or store title, add the trademark attribution line to `THIRD-PARTY-NOTICES.md` and the README when the feature is mentioned, and have the maintainer read the terms once before the first release with casting.
- A Styled Media Receiver registration (C3) is under the Cast Developer Console terms; same check.

## 7. Risks, open decisions, phases

### 7.1 Open questions for C0

1. Does `CC1AD845` launch, and does a `LOAD` of a `/public/session/.../track/0` m4b play with seeking, over plain http and over public https?
2. Does the receiver accept an unauthenticated sender (no `deviceauth`) for LAUNCH and LOAD on the models the maintainer has?
3. Status cadence: pushed periodically or only on change?
4. Does a rate change work on the Default Media Receiver, and the range?
5. Queue support with preload for gapless (C3 only).
6. Time to first sound for a large m4b.
7. Does a hostname that resolves only on the local DNS fail?
8. On Android: does NSD discovery in the `:core` process work, which permission is needed, does the foreground service survive an hour of screen-off casting.

### 7.2 Risks

| Risk | Likelihood | Effect | Mitigation |
|---|---|---|---|
| Unofficial sender breaks on a firmware change, or devices require authenticated senders | medium over years | Casting stops until fixed | Track PyChromecast (actively maintained, pushed 2026-12-15) as a canary; fall back to Option 2 on Android; casting is isolated behind `IAudioOutput` so removal is cheap |
| ABS public session route missing on an older server or blocked by an SSO proxy | medium | LOAD fails | Clear error; document the proxy exemption; require a server version in the docs once C0 tells us which |
| Private CA https or local-only DNS names | medium for self-hosters | LOAD fails | Error text; docs |
| No real device for the agent; behaviour unverified until the maintainer tests | certain | Rework in C1 | C0 and the checklist; fake receiver built from the protocol write-ups and PyChromecast, not from imagination |
| Android background limits kill the core while casting | low-medium | Casting stops when screen is off | Foreground service state mirrors `BookPlayer`; C2 hour test; if needed, a dedicated foreground notification while casting |
| Android 17 local-network permission model changes | medium | Discovery or TCP to LAN blocked | Read the full pages in C2; the system picker fallback |

### 7.3 Decisions for the maintainer

1. One C++ sender for desktop and Android (my recommendation), or Google's Cast framework through Media3 `CastPlayer` on Android. Recommend the C++ sender: one brain, one implementation, no GMS, tested in `ctest`. Cost: we own discovery and the picker on Android. Fall back to `CastPlayer` only if C0 shows receivers require device authentication.
2. Real device: C0 and C1 cannot be accepted without one. Which devices does the maintainer have (a Chromecast, a Google Home speaker, a Nest Hub), and can they test at the end of C0 and C1? Recommend: yes, one older and one newer device, plus a speaker group if available.
3. Receiver: Default Media Receiver now (recommended), Styled Media Receiver in C3 ($5, and the maintainer's Google account). Recommend: decide at C3; no custom receiver ever unless chapter text on the TV is wanted.
4. Quit behaviour on the desktop: stop casting when Oriel quits (recommended, because the ABS session closes and the stream would die anyway), or keep casting with the core running in the background.
5. Volume and sleep fade: while casting, volume is the device's and the sleep timer ends with a plain pause, no fade (recommended). The alternative, a fade by stepping the device volume, can leave the speaker quiet if the app dies mid-fade.
6. Security stance: the public session URL carries no token (recommended and implemented), accept that anyone who learns the URL can hear that book while the session is open, accept no cover art on the receiver for non-expiring tokens. The alternative, a core-side proxy, I reject for the reasons in 2.2.

### 7.4 Phases

| Phase | Work | Days |
|---|---|---|
| C0 | `CastMessageCodec`, `CastChannel`, minimal `CastSession`, throwaway CLI and the fake receiver; run against the maintainer's device; answer 7.1; update this document with the facts | 3-4 |
| C1 | Codec and channel hardened (3-4 days), `ICastDiscovery` with QMdnsEngine and "add by IP" (2-3), `CastAudioOutput` plus `RoutingAudioOutput` plus the `IAudioOutput` and `PlayerController` changes plus `AudioTrack::publicUrl` (4-6), fake receiver and the test list in 6.7 (3-4), IPC object, `CastController` and the QML popover (3-4); macOS and Windows build checks 1-2 are inside these ranges | 16-23 |
| C2 | `AndroidCastDiscovery` (JNI, NsdManager) 2-3, permission flow and settings 2, service lifecycle and the screen-off test 2-3, phone `CastSheet.qml` 1-2, Auto and call interplay 1-2 | 8-12 |
| C3 | Queue preload (if supported) 2-3, Styled Media Receiver 1, cover 1, error texts and docs 1, group check 0-1 | 4-7 |

Total C0 to C3: 31 to 46 focused-agent-days. A realistic first usable cut is C0 plus the C1 core without the picker polish, about 12 to 16 days, which would let the maintainer cast from the desktop to a device.

## 8. Sources (fetched or searched 2026-12-18; the Google pages show no date)

- Google Cast, Web Receiver overview and receiver types: `https://developers.google.com/cast/docs/web_receiver`
- Google Cast, registration, $5 fee, Default Media Receiver needs no registration, device registration: `https://developers.google.com/cast/docs/registration`
- Google Cast, supported media: `https://developers.google.com/cast/docs/media`
- Google Cast, developer overview (sender platforms): `https://developers.google.com/cast/docs/developers`
- Google Cast, Android sender integration (CastContext, discovery rules): `https://developers.google.com/cast/docs/android_sender/integrate`
- Android Developers, Media3 CastPlayer getting started: `https://developer.android.com/media/media3/cast/create-castplayer`
- Android Developers, Media3 Cast options (`CastParams`): `https://developer.android.com/media/media3/cast/customize-castoptions`
- Android Developers, `RemoteCastPlayer` reference (speed limits): `https://developer.android.com/reference/androidx/media3/cast/RemoteCastPlayer`
- Android Developers, local network permission and nearby Wi-Fi devices (search results only, not read in full): `https://developer.android.com/privacy-and-security/local-network-permission`, `https://developer.android.com/develop/connectivity/wifi/wifi-permissions`
- Google Cast web receiver reference, `SetPlaybackRateRequestData`: `https://developers.google.com/cast/docs/reference/web_receiver/cast.framework.messages.SetPlaybackRateRequestData`
- Google Cast SDK Additional Developer Terms and UX guidelines (search result quotes only): `https://developers.google.com/cast/docs/terms`, `https://developers.google.com/cast/docs/ux_guidelines`
- Cast v2 protocol notes (framing, TLS, namespaces, CONNECT, LAUNCH): `https://docs.rs/crate/gcast/0.1.5/source/PROTOCOL.md`
- Open Screen libcast README and licence: `https://chromium.googlesource.com/openscreen/+/HEAD/cast/README.md`, `https://chromium.googlesource.com/openscreen/+/HEAD/LICENSE`
- Audiobookshelf server source, v2.39.0 (read with `gh api`): `server/controllers/SessionController.js` (`getTrack`), `server/routers/PublicRouter.js`, `server/Server.js` (mounts and CORS), `server/auth/TokenManager.js` (token expiry), `server/managers/PlaybackSessionManager.js` (`startSession`)
- Repository metadata for licences and activity (GitHub API): nitroshare/qmdnsengine (MIT, 2025-09-06), thibauts/node-castv2 (MIT, 2022-07), home-assistant-libs/pychromecast (MIT, 2026-12-15), vishen/go-chromecast (Apache-2.0, 2026-11-14), rundgong/castr (no licence shown, 2021)
- Community, not Google: Home Assistant Cast integration docs and forum threads on plain-HTTP LAN audio and HTTPS or DNS failures; Emby forum thread on HTTPS and local names.

## 9. What I could not verify

- Anything on a real Chromecast: every receiver behaviour in 3.3 and 5.3 beyond the lines marked verified.
- The `CC1AD845` string on a Google page; the `CastMessage` field numbers; heartbeat interval; TXT keys; that the Default Media Receiver needs no `deviceauth`.
- That ABS public session URLs behave the same on older servers than 2.39.0, and how session ids are generated.
- Media3 `CastPlayer` and Cast SDK behaviour in a secondary process; whether F-Droid rejects the GMS Cast dependency.
- Android permission requirements for Cast-style mDNS discovery on Android 13 to 17 (only search-result summaries were read).
- Windows `DnsServiceBrowse` availability, Avahi's licence, QMdnsEngine's behaviour with multiple Windows interfaces.
- Legal reading of the Cast SDK terms for a protocol-level sender.
