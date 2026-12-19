<!-- SPDX-License-Identifier: MIT -->
# Oriel: casting to Sonos, DLNA/UPnP and AirPlay speakers, design

Status: design only, written 2026-12-18. No app code was written or built. It extends `docs/cast-design.md` (the Chromecast design, called "the Cast design" below) and reuses its architecture. Effort is in focused-agent-days (one agent, one full day, no waiting on hardware), judged, not measured. Not legal advice.

Evidence labels, as in the Cast design: **verified** (page read on 2026-12-18, source in section 9), **community** (forum, third-party project or vendor page, not Sonos or a standards body), **from memory** (to be checked in S0) and **unverified**. Every Google, Sonos or Apple page I fetched shows no publication date; "fetched 2026-12-18" is the only date I can give. Maintainer facts: 2 or 3 Sonos speakers, not grouped and not stereo-paired, model and generation unknown (S1 or S2 unknown), plus a JBL Chromecast speaker. Groups are therefore "handle gracefully, test later".

## Summary

1. Sonos does not speak Chromecast. The only practical third-party LAN control is the old UPnP/SOAP interface on port 1400 (AVTransport, RenderingControl), which Sonos has never documented or officially supported (**community**; a 2020 forum thread and several projects say it still worked on S2). Sonos's official routes are a cloud API (developer account, OAuth, internet round trip) and a LAN API that appears to be limited to partners (**community**, unverified). Recommendation: speak plain UPnP AV to Sonos and to any generic DLNA/UPnP renderer, as one protocol with a Sonos quirks profile.
2. The Cast design carries over almost unchanged. The speaker fetches `/public/session/{id}/track/{n}` itself, no token reaches it, and `PlayerController` stays the single brain. `CastAudioOutput` becomes `RemoteRendererOutput` which drives a `RendererProtocol`; Chromecast and UPnP AV are the first two implementations. Delta list in section 3.7.
3. Playback speed will not work on Sonos. The AVTransport `Play` action's `Speed` argument allows only `1` on Sonos (**community** doc scraped from the device description). Oriel disables the speed control while a Sonos is the route and says why. Generic DLNA renderers may allow other values; we read that from the device's service description instead of guessing.
4. The device is the clock. We poll `GetPositionInfo` (1 s resolution, `RelTime`) every 2 s and interpolate, exactly like the Cast position model. We do not subscribe to UPnP events in v1, because that needs an inbound HTTP listener, which the Cast design already rejected (firewall prompts).
5. Audio formats: Sonos lists AAC-LC, HE-AAC, MP3, FLAC, Ogg Vorbis and WMA, over HTTP and HTTPS (**verified**). `.m4b` and Opus are not mentioned anywhere I read. M4B is MP4/AAC, so it will probably work but that is **unverified**; Opus on Sonos should be assumed unsupported until S0 proves otherwise.
6. AirPlay 2: not realistic as a from-scratch Qt sender. The protocol is proprietary and only partly reverse-engineered; the open projects I found are receivers or Python clients and name FairPlay and MFi authentication as the blockers. Recommendation: no in-app AirPlay. On macOS and iOS the OS route picker is the right answer; on Windows, Linux and Android there is no good option, and Sonos speakers are reachable through UPnP anyway.
7. Discovery: mDNS `_googlecast._tcp` (QMdnsEngine, already chosen) plus SSDP `M-SEARCH` over UDP 239.255.255.250:1900. SSDP is about 300 lines of our own code on `QUdpSocket`; no maintained permissive Qt SSDP library turned up (QtUPnP is GPL-3.0, **verified** by search result). One "Cast to speaker" picker lists all devices with a protocol badge and honest limits.
8. Android: UPnP discovery is multicast UDP, not NSD, so the `:core` process needs a multicast lock and the local-network permission flow from the Cast design. In-app list, not the system `MediaRouter` picker (section 5).
9. Legal and branding: use "Sonos" only as a plain device name; no "Works with Sonos" badge, no DLNA or AirPlay logos; the Sonos "Authentication" connection-security setting (default off) may break UPnP control if a user turns it on.
10. Cost: S0 to S3 about 21 to 32 focused-agent-days on top of the Cast design; the extra for the generalisation is smaller if it is done inside C1 instead of after it.

## Milestones

| # | Milestone | Days | Exit criterion |
|---|---|---|---|
| S0 | Spike: UPnP AV client plus fake renderer, run on the maintainer's Sonos units | 2-3 | A throwaway CLI finds each Sonos by SSDP, loads a `/public/session/...` mp3 and an m4b, seeks, reads `GetPositionInfo`, reads the AVTransport service description (is `Speed` limited?), sets volume. The open questions of section 7.1 answered with evidence. Without a real unit this is reported as "not proven" |
| S1 | Desktop: SSDP discovery, `RendererProtocol` refactor, `UpnpAvProtocol`, Sonos profile, one picker | 10-14 | Fake-renderer tests in ctest, handoff both ways, listened time correct, speed disabled with a label on Sonos, real-device checklist (section 6.3) passes on Linux with at least one Sonos |
| S2 | Android | 5-8 | Multicast lock, permission flow, discovery in `:core`, in-app picker, screen-off hour on a Sonos |
| S3 | Polish | 4-7 | `SetNextAVTransportURI` for multi-file books, group/coordinator handling tested on a real group, UPnP event subscription (optional), generic DLNA renderer fixes, error texts, "Authentication" setting hint |
| | Total S0-S3 | 21-32 | |
| S4 | AirPlay (not recommended) | 20-40+ (guess) | Only if the maintainer insists; section 2.2 |

If the Cast design's C1 has not been built yet, do the `RendererProtocol` split inside C1: it adds about 2 to 3 days there and removes about 3 to 4 days of refactor from S1. S0 can run in parallel with C0 (same fake-server skills, different protocol).

## 1. Sonos

### 1.1 What the options are

| Route | Needs | Verdict |
|---|---|---|
| UPnP/SOAP on port 1400 (AVTransport, RenderingControl) | Nothing: LAN, no account | Recommended, with the risk that Sonos has never supported it |
| Sonos Control API (cloud, JSON, `api.ws.sonos.com/control/api/v1`) | Developer account, integration credentials, OAuth 2.0, internet round trips for every command | Rejected |
| Sonos LAN API (newer, local) | Reported to need a client certificate and partner approval | Not usable, unverified |
| AirPlay 2 to Sonos | A full AirPlay sender | Section 2.2 |

Evidence:

- **UPnP is real but unofficial.** SOAP calls go to port 1400, e.g. `/MediaRenderer/AVTransport/Control` and `/MediaRenderer/RenderingControl/Control`; each speaker publishes `http://{ip}:1400/xml/device_description.xml`; discovery is an SSDP `M-SEARCH` to UDP 1900 on 239.255.255.250 for the ZonePlayer device type (**community**, `svrooij.github.io/sonos-api-docs/sonos-communication.html`, fetched 2026-12-18). The same page also mentions a newer secure endpoint at `https://{ip}:1443/api` that it does not cover (**community**; I did not investigate it).
- **S1 versus S2 at the UPnP level.** Community developers reported in June 2020 and January 2021 that UPnP was still present on S2 and that they saw no difference between S1 and S2 apart from a `swGen` field in the device XML (**community**, Sonos forum thread "UPnP, S2 and Control API on the LAN", fetched 2026-12-18; no Sonos staff in the excerpt I got). A vendor page says that as of early 2026 UPnP still works on Era 100, Era 300 and Arc Ultra and that Sonos is "gradually transitioning" to a newer local REST API (**community**, vendor claim seen only in a search summary; unverified). Another poster says Sonos is deprecating unofficial UPnP "slowly through updates" (**community**, undated, secondhand). One S1 user reports a firmware update removed an AVTransport path their script used (**community**). I found no official Sonos statement that UPnP will be removed or kept. A Sonos reply says both would be kept "indefinitely" (**community**, undated, from a search summary). So the honest status: works today on the evidence I have, can break on any firmware update, and nobody at Sonos has promised it.
- **Authentication setting.** Sonos's support page "Adjust Connection Security settings" says an Authentication option applies to "third-party integrations that use Sonos cloud and Local Area Network (LAN) APIs", names Control4, Lutron, Direct Control integrations and AirPlay connectivity, and defaults to OFF; it warns that functionality "may be interrupted" if changed (**verified**, fetched 2026-12-18). It was introduced around July 2025 (**community**, forum quote). Whether it blocks plain UPnP on port 1400 is **unverified**; the maintainer should test with it on during S0 and S1 acceptance. The error text for failing SOAP calls should mention the setting.
- **Cloud Control API.** Official docs describe a REST/JSON API and OAuth with client credentials from an integration manager (search results, **verified** only as far as the snippet). For arbitrary audio it offers `audioClip` (short clips, MP3 and WAV documented) and `loadStreamUrl` (described by a community answer as for radio streams, with a reported 501 problem) and a cloud queue (a service hosting a queue). I did not read the `loadStreamUrl` page, so its parameters and restrictions are **unverified**. Every command goes via Sonos's servers and needs an account and credentials owned by the maintainer; a free open-source app cannot ship such a secret, and users would have to create their own developer integrations. Rejected.

### 1.2 The UPnP actions we need

From the `AVTransport` documentation scraped from a Sonos speaker (**community**, `sonos.svrooij.io/services/av-transport`, fetched 2026-12-18):

| Action | Arguments | Use in Oriel |
|---|---|---|
| `SetAVTransportURI` | `InstanceID` (0), `CurrentURI`, `CurrentURIMetaData` (DIDL-Lite) | load the track |
| `Play` | `Speed` (allowed value: `1`) | play |
| `Pause`, `Stop` | none | pause, stop |
| `Seek` | `Unit` (`REL_TIME` as `hh:mm:ss`; also `TRACK_NR`, `TIME_DELTA`), `Target` | seek; error 701 when not seekable or not the coordinator, 710 seek mode unsupported, 711 bad target |
| `GetPositionInfo` | none | outputs `Track`, `TrackDuration`, `TrackMetaData`, `TrackURI`, `RelTime`, `AbsTime` |
| `GetTransportInfo` | none | `CurrentTransportState` (state names to be taken from the device in S0), `CurrentTransportStatus` |
| `GetMediaInfo` | none | `CurrentURI`, used to detect that someone else started something else |
| `SetNextAVTransportURI` | `NextURI`, `NextURIMetaData` | gapless next file (S3) |
| `ConfigureSleepTimer` | `hh:mm:ss` | not used; our sleep timer is the single one |

`RenderingControl` volume: the actions `SetVolume`, `GetVolume`, `SetMute` with channel `Master` are from memory and not on a page I fetched; S0 confirms their names and ranges (Sonos volume is an integer 0 to 100, **from memory**).

### 1.3 Playing a URL

- **Plain `http://` URL and metadata.** Community material (SoCo mailing list, Sonos forum) says plain `http://` MP3 files and radio streams can be played, that the `x-rincon-mp3radio://` scheme is an undocumented prefix Sonos itself uses for stored radio stations, and that SoCo rewrites `http://` to it for streams; one answer suggests an empty DIDL block may be needed (**community**, 2016 to 2017 threads; behaviour on current firmware **unverified**). For audiobooks we want a seekable file, not a radio stream. My inference, not found in any source, is that the radio prefix makes Sonos treat the URL as a live stream with no seeking, and a Home Assistant thread reports an ABS book failing with a media-type error through that prefix (**community**, `community.home-assistant.io/t/.../763320`, snippet only). Decision: send the plain `http://` URL with proper DIDL-Lite metadata (title, author, a `res` element with `protocolInfo` and duration) and do not use the radio prefix. S0 compares both on the maintainer's Sonos units. The DIDL `upnp:class` to use is **unverified**; take it from what the Sonos app itself shows in `GetPositionInfo.TrackMetaData` for a file.
- **Range requests.** Sonos's streaming guide says Sonos sends a `Range` request when resuming or seeking, wants 206 responses, 416 for bad ranges, an accurate `Content-Length`, and `HEAD` support or "listeners won't be able to seek" (**verified**, `docs.sonos.com/docs/streaming-basics`, fetched 2026-12-18; written for music services, but it is the best statement of the player's behaviour I have). ABS `res.sendFile` gives ranges and `Content-Length` (Cast design 2.2, **verified** in server source). Whether the public route answers `HEAD` correctly is **from memory** (Express routes a `GET` handler for `HEAD`); S0 tests it with `curl -I`.
- **Formats.** Developer page: AAC-LC, HE-AAC, HEv2-AAC in `.m4a`, `.mp4`, `.aac`; FLAC; MP3 (16 to 48 kHz); Ogg Vorbis; WMA; sample rates up to 48 kHz; HTTP and HTTPS; fragmented MP4 supported; VBR MP3 needs a Xing TOC for scrubbing (**verified**, `docs.sonos.com/docs/supported-audio-formats`). Support page: mono or stereo, up to 48 kHz, lossy up to 320 kbps, and a 16-bit FLAC/ALAC limit on the S1 controller app (**verified**, `support.sonos.com/en/article/supported-audio-formats-for-sonos-music-library`). Not mentioned on either page: `.m4b`, Opus. Rule for Oriel: allow by file extension and codec from the ABS track metadata: mp3, m4a, m4b (try it, flag it "may not play" until S0 says), aac, flac, ogg (Vorbis only); everything else shows "Sonos cannot play this file format" before sending. Variable-bitrate MP3 without an index will scrub badly; we cannot fix that.
- **HTTPS.** The developer page lists HTTPS as a transport. Which certificate authorities a Sonos trusts is **unverified**; assume public CAs only, as for Chromecast (Cast design 2.3). Plain `http://` on the LAN is the safe path.
- **Reachability and authentication.** The speaker, not the phone, fetches the URL, so the same constraints as in Cast design 2.1 and 6.6 apply: not `localhost`, no VPN-only server, no SSO proxy in front of `/public/`. The public session URL needs no token, so nothing secret reaches the speaker. Local DNS names are a bigger risk than on Chromecast, because Sonos uses its own resolver config from DHCP as far as I know (**unverified**); the same "try the server's IP" hint applies.

### 1.4 Playback rate

Sonos's `Play` action accepts only `Speed` = `1` (**community**). I found no Sonos speed or tempo feature in the developer docs I read (**unverified**: absence of evidence). Consequences for an audiobook player, where 1.25x to 1.5x is normal use:

| Option | Result | Cost | Verdict |
|---|---|---|---|
| A. Disable speed while a Sonos is the route | Honest, simple. The label says "Speed is not supported by Sonos" and the slider shows 1.0x | none | Recommended |
| B. Oriel proxies the file through `ffmpeg -af atempo=` on the core machine | Works for any speed, but defeats the design: the book streams through the phone or PC, an inbound listener is needed (firewall prompts), seeking in a live-transcoded stream is poor (Jellyfin users report transcoded streams not seeking on Sonos, **community**), listened-time and position math must account for the rate | large | Rejected |
| C. Ask ABS to transcode with tempo | I know of no such ABS feature (**unverified**; ABS HLS transcode has no tempo option as far as I remember) and the Cast design already rules out HLS | n/a | Not available |
| D. Pitch-correct speed on the device by Sonos | not exposed | n/a | Not available |

Position math stays simple because rate is always 1 on Sonos. When the user hands a 1.5x listening session to a Sonos, `PlayerController` keeps its stored speed but sends 1.0 to the output (`RendererCapabilities::supportsRate == false` makes `RemoteRendererOutput::setRate` a no-op) and the UI shows the effective speed 1.0x with a note. The stored speed returns when the route goes back to this device.

### 1.5 Queue versus single URI, sleep timer, volume

- Single URI per file (`SetAVTransportURI`), not the Sonos queue. The queue actions (`AddURIToQueue` and others) exist (**community**) but add a persistent queue in the Sonos app that the user did not ask for. A single URI makes the Sonos controller show "line-in style" playback of one item. Multi-file books: `finished` then next `SetAVTransportURI`, a short gap; S3 tries `SetNextAVTransportURI` (listed in the same Sonos AVTransport documentation) for a gapless handover.
- Sleep timer: ours, ends with `Pause`. We do not call Sonos's own `ConfigureSleepTimer` (two timers would fight).
- Volume: `RenderingControl` `Master` volume, a slider that sets the speaker's volume, no fade (same decision as Cast design 6.4).

### 1.6 Groups, stereo pairs, coordinator

- Playback commands must go to the group coordinator. Sonos returns error 800 for several actions sent to a non-coordinator, `Seek` can fail with 701 there, and on a non-coordinator `GetTransportInfo` always returns PLAYING (**community**, same AVTransport page).
- The topology lives in a separate `ZoneGroupTopology` service (name from memory, not read), whose `GetZoneGroupState` I expect to list coordinator and members (**unverified**; S0).
- The maintainer's speakers are ungrouped and unpaired, so v1 treats each discovered Sonos as its own coordinator. Handling gracefully means: if a speaker reports it is a member of a group (its current URI starts with `x-rincon:` pointing at another unit, **from memory**), the picker shows it as "Part of a group, control the group's main speaker" and sends commands to the coordinator when known, or greys it out when not. Stereo pairs and bonded home-theatre sets appear as one logical player to the coordinator (**from memory**). Tested in S3 if the maintainer groups two units; no acceptance of v1 depends on it.

### 1.7 Interruptions

The Sonos app, a voice assistant or another phone can take the speaker over. We detect it in the poll: transport state STOPPED or PAUSED without our command, or `GetMediaInfo.CurrentURI` not equal to the one we loaded. That maps to the two optional `IAudioOutput` signals the Cast design already adds: paused externally goes to `playStateChangedExternally(false)`; taken over goes to `routeLost`. A track end looks like STOPPED near `TrackDuration`; we treat it as `finished` only when the position is within 2 s of the duration (heuristic, **to be tuned in S0**).

## 2. Other protocols

### 2.1 Generic DLNA / UPnP AV renderers

Many TVs, receivers and network speakers expose a `MediaRenderer:1` device with the same AVTransport and RenderingControl services, so `UpnpAvProtocol` serves them too. The standard is the UPnP Device Architecture and AV services, now published as ISO/IEC 29341 (the table of contents of 29341-3-10 lists `SetAVTransportURI`, `GetPositionInfo` and `Seek` as actions; **verified** via search result; I could not read the AVTransport PDF text, so exact argument rules are **from memory**). Differences from Sonos that we handle by reading the device, not by assuming:

- `Play` `Speed`: the spec defines it with an allowed-value list in the service description (SCPD). `supportsRate` is true only if that list contains a value we can use (for example more than `1`); S0 verifies with a device that has it. Most renderers will be `1` only.
- Seek: the supported modes are advertised by the device (`REL_TIME` is the common one); fall back to "no seek" if `GetCurrentTransportActions` does not offer it (**from memory**).
- Accepted formats: from `ConnectionManager` `GetProtocolInfo` (**from memory**); used to refuse a file before sending.
- Status: `GetTransportInfo` and `GetPositionInfo` polling works everywhere; `LastChange` eventing is optional.

DLNA is a trademark and a certification program; we do not claim DLNA support, we say "UPnP speakers". Generic renderers are labelled "Other speaker (UPnP)" and treated as best effort.

### 2.2 AirPlay 2

Honest feasibility: not realistic as an in-app sender, for these reasons.

- The open "Unofficial AirPlay Protocol Specification" is reverse-engineered, says it may be inaccurate and incomplete, and does not explain the FairPlay authentication used to protect iOS and macOS audio and screen content (**verified**, `openairplay.github.io/airplay-spec`, search summary of 2026-12-18; I read only the summary). Pairing is required in newer protocol versions (same source).
- The open AirPlay 2 projects I found are receivers (openairplay's `airplay2-receiver` in Python, `shairport-sync` as the reference); the first lists missing FairPlay v2, accurate audio sync, MFi authentication, PTP and "Sender implementation" (**verified** via README snippet). `pyatv` is a Python client that can stream files to AirPlay devices (**verified** as described on PyPI search results); how much of AirPlay 2 pairing and encrypted audio it covers, and its licence, are **unverified**. It is Python, so not linkable.
- Sonos accepts AirPlay (the security page mentions "AirPlay connectivity", **verified**), but so does UPnP, which is far simpler.
- A from-scratch Qt implementation would mean pairing (SRP and curve25519 style steps, **from memory**), RTSP, encrypted RTP audio and PTP timing for multi-room. I would not estimate it below 20 days with real devices, and I rate the chance of a robust result without reference hardware as low. Estimate in the table is a guess.

Recommendation: do not implement AirPlay. Per platform:

| Platform | AirPlay answer |
|---|---|
| macOS, iOS | Use the OS. `AVRoutePickerView` is the system route-picker button of AVKit (my memory of it; the Apple page I fetched returned only a title, so **unverified**). It only helps if audio goes through AVFoundation. On macOS, AirPlay devices also appear as system sound outputs, so Oriel's normal audio already goes there without any code (**from memory**). A small native shim in the Qt app could embed the picker button; defer to S3 or later |
| Windows | No built-in AirPlay sender in Windows (**from memory**); use UPnP to Sonos |
| Linux | PipeWire has an RAOP (AirPlay 1 style) sink module (**from memory**, not AirPlay 2 for all devices); outside Oriel, system-level. Sonos via UPnP |
| Android | No system AirPlay (**from memory**). Chromecast built in and UPnP |

## 3. Architecture

### 3.1 The family

```
IAudioOutput  (unchanged, src/audio/audiooutput.h + the two optional signals from the Cast design)
  QtAudioOutput, Media3AudioOutput           local
  RemoteRendererOutput                       was CastAudioOutput: maps IAudioOutput onto a RendererProtocol
RoutingAudioOutput                           unchanged: local or one RemoteRendererOutput
RendererProtocol (abstract, in src/renderer/)
  ChromecastProtocol                         wraps CastChannel + CastSession from the Cast design
  UpnpAvProtocol                             SOAP client; profiles: SonosProfile, GenericProfile
IRendererDiscovery
  MdnsCastDiscovery (QMdnsEngine), AndroidNsdCastDiscovery, SsdpDiscovery, FakeRendererDiscovery
RendererController (QObject in OrielCore)    was CastController: merged device list, connect, capabilities
```

`RendererProtocol` interface, in words (names are proposals, not an external API):

- Lifecycle: `connectToDevice(RendererDevice)`, `disconnectFromDevice()`, signals `connected`, `disconnected(reason)`.
- Transport: `load(url, mime, metadata, startMs, autoplay)`, `play()`, `pause()`, `stop()`, `seek(ms)`, `setRate(r)`, `setVolume(0..1)`, `setMuted(bool)`, `preloadNext(url, mime, metadata)`.
- Status in: signal `statusUpdated(RendererStatus{ state, positionMs, durationMs, rate, uriMatches })` and `externallyChanged(kind)`, `errorOccurred(code, text)`.
- `RendererCapabilities capabilities()` after connect.

```
RendererCapabilities {
  supportsRate        bool   // Chromecast: expected true 0.5-2.0 (unverified); Sonos: false; generic: read from device
  rateMin, rateMax    double
  supportsGapless     bool   // preloadNext works (Chromecast queue, UPnP SetNext)
  supportsSeekWhilePlaying bool
  startPositionInLoad bool   // Chromecast LOAD has currentTime; UPnP needs SetURI then Seek
  supportsVolume      bool
  statusIsPushed      bool   // Chromecast pushes, UPnP polled
  acceptedFormats     set    // by extension and codec
  positionResolutionMs int   // Chromecast fine, UPnP 1000
  kind                enum { Chromecast, Sonos, Upnp }
}
```

`RemoteRendererOutput` is the old `CastAudioOutput` with one change: it asks capabilities instead of knowing Chromecast. Everything in Cast design 5.5 (URL mapper that refuses token URLs, interpolated position, `routeLost`, `playStateChangedExternally`, `rebindOutput`) stays.

### 3.2 Discovery

| Protocol | Service | Library | Notes |
|---|---|---|---|
| Chromecast | mDNS `_googlecast._tcp` | QMdnsEngine (MIT) | per the Cast design |
| UPnP/Sonos | SSDP `M-SEARCH`, UDP 239.255.255.250:1900 | own `SsdpDiscovery` (about 300 lines) | search target `urn:schemas-upnp-org:device:MediaRenderer:1` and Sonos's ZonePlayer type, which the svrooij page says is the Sonos search target (**community**); exact strings from the device in S0 |

SSDP details (**from memory** of UPnP Device Architecture, to be confirmed): send `M-SEARCH * HTTP/1.1` with `HOST`, `MAN: "ssdp:discover"`, `MX`, `ST`, several times 1 to 2 s apart over each non-loopback IPv4 interface (bind per interface, set the multicast interface); listen for unicast responses with `LOCATION`, `USN`, `ST`; fetch the `LOCATION` XML with `QNetworkAccessManager`, read `friendlyName`, `modelName`, `manufacturer`, `UDN` and the service list (`controlURL`, SCPD) with `QXmlStreamReader`; Sonos is recognised by `manufacturer` and `modelName`. Also listen passively for `NOTIFY ssdp:alive/byebye`, but only while the picker is open.

Why not a library: QtUPnP (ptstream) is GPL-3.0 (**verified**, GitHub search snippet), which conflicts with an MIT app plus LGPL Qt. KDE `upnp-lib-qt` uses KDSoap and its licence I did not confirm. `libmicrossdp` and `lssdp` are MIT but small C libraries for discovery only (**verified** by search snippets), and we would still write SOAP and the description fetch. libupnp (BSD-style) and Platinum (GPL or commercial, from memory) were not checked. Recommendation: own code, `src/renderer/ssdp_discovery.*` and `src/renderer/soap_client.*` using Qt Network and Qt XML-free streaming reader. No new third-party licence row for the UPnP side.

"Add by IP" works for both: a typed host on port 1400 is tried as a Sonos, on 8009 as Chromecast. Discovery runs while the picker is open plus 30 s, as in the Cast design. A remembered device is retried directly by host.

De-duplication: a JBL Chromecast speaker and a Sonos appear once each. If a device advertises both Cast and UPnP, we list both rows labelled with the protocol and let the user choose; the Chromecast row is first, because it supports speed. No fancy merge by name.

### 3.3 Threading

Same as the Cast design: everything is asynchronous on the core's thread (`QUdpSocket`, `QNetworkAccessManager`, `QSslSocket`). Poll timers are `QTimer`s in the core, not threads. No inbound TCP listener in v1.

### 3.4 Position and accounting when the device is the clock

The model in Cast design 6.1 holds: last device time plus arrival time, interpolated by the 4 Hz tick, with `accrue()` driven by `wantPlay_ && !buffering_`.

UPnP specifics:

- Source: `GetPositionInfo.RelTime` (`hh:mm:ss`, whole seconds, so the error is up to 1 s) polled every 2 s while playing, every 5 s while paused, together with `GetTransportInfo`. A correction threshold of 2.5 s instead of the Cast design's 1.5 s. Poll count is two small SOAP POSTs per 2 s; negligible on a LAN, but also battery on Android, hence S2 tests it.
- `RelTime` is relative to the current track, which is the file we loaded, so the file-relative offset that `PlayerController` already handles maps one to one.
- Buffering: transport states that mean "transitioning" map to `bufferingChanged(true)`; the exact state names the speaker returns are taken from S0 (not guessed here).
- Start position: no `currentTime` in the load. Sequence `SetAVTransportURI`, wait until the transport is ready, `Seek` to the start position, then `Play`; during S0 verify that a seek before the first `Play` is accepted on Sonos (**unverified**; the doc says `Seek` fails with 701 when it is "not seekable", which may include "not yet loaded"). `startPositionInLoad=false` tells `RemoteRendererOutput` to do this sequence.
- Events (`SUBSCRIBE` with a callback URL, `LastChange`) would give push updates but need our core to run an HTTP server reachable by the speaker. The Cast design rejected an inbound listener for good reasons (firewalls, Android). So v1 polls. S3 may add optional eventing on desktop only.
- Listened time: unchanged. Rate is 1.0 on Sonos, so the wall-clock formula is trivially right.

### 3.5 Session lifetime and disconnect fallback

UPnP is connectionless: there is no "session" to keep. Our liveness check is the poll: 3 failed polls in a row (about 6 s) means the speaker is gone, which triggers `routeLost(lastPositionMs)`, and `RoutingAudioOutput` returns to the local output paused (Cast design 6.2: never start local sound by surprise). The ABS session stays open as in the Cast design; a reopen triggers `rebindOutput()` which re-sends `SetAVTransportURI` with the new public URL. On quit, desktop sends `Stop` and closes the ABS session (same as Cast decision 4).

### 3.6 UI capability flags

`RendererController` exposes `capabilities` over the IPC `cast` object (new read-only property group). QML binds to them: the speed control is disabled when `!supportsRate` and shows the label "Speed not supported by this speaker"; the sleep fade is already off; the volume slider hides if `!supportsVolume`; the seek bar shows a coarser position tick when `positionResolutionMs >= 1000`.

### 3.7 Delta list: what changes in `docs/cast-design.md`

1. Rename `CastAudioOutput` to `RemoteRendererOutput`, `CastController` to `RendererController`, `ICastDiscovery` to `IRendererDiscovery`; `CastSession` and `CastChannel` stay Chromecast-only under `ChromecastProtocol`. The `abp_cast` CMake library becomes `abp_renderer` (or keeps `abp_cast` for the Chromecast files and adds `abp_upnp`).
2. Add the `RendererProtocol` interface and `RendererCapabilities` (section 3.1).
3. IPC object stays named `cast` for compatibility; additive properties per device: `kind`, `capabilities`; the commands `cast.connect(id)` are unchanged. `kProtocol` still unchanged.
4. Section 3.3 of the Cast design (what the Default Media Receiver does) turns into the Chromecast row of the capability table; its "rate unverified" becomes `supportsRate` read at connect time.
5. `AudioTrack::publicUrl` and the token-refusing mapper are reused unchanged.
6. The 4 Hz interpolation (6.1) gains a per-protocol resolution and correction threshold.
7. Speed clamp (summary item 7) changes from "0.5 to 2.0 while casting" to "range from the active renderer's capabilities".
8. Android discovery section gets a second source (SSDP with a multicast lock) next to NSD.
9. Milestones C0 to C3 stay; the S-milestones here are added, and C1's picker is already the shared picker.
10. Legal section 6.8 gains the trademarks in section 6 below.

## 4. UI

- One picker, label "Cast to speaker" (button tooltip and sheet title). First row "This device", then devices, each with: icon by kind (a generic speaker for Chromecast, Sonos, UPnP; the TV icon only if the model says display, from the device XML or Cast TXT, **from memory**), device name, a small protocol line ("Chromecast", "Sonos", "UPnP"). We do not draw vendor logos.
- Limits shown honestly, in the row after connecting and in the Now Playing subtitle: "Playing on Kitchen (Sonos). Speed is fixed at 1.0x." Before connecting, the row shows the same note in grey so the user can decide.
- Failure texts are specific: unsupported format ("Sonos can't play this file type"), server not reachable from the speaker, "the Sonos app's Authentication setting may block control", "this speaker is part of a group".
- Desktop: popover from the Now Playing bar. Phone: bottom sheet. Same QML list component as in the Cast design.
- **Android picker.** Options: (a) the system output switcher or an `androidx.mediarouter` route list; (b) our in-app list. I could not read the Android MediaRouter overview page (HTTP 404 on the URL I tried), so what follows is **from memory**: `MediaRouter` can list routes published by route providers, but showing Sonos or UPnP devices there would mean writing our own route provider, and the Cast route belongs to the Cast framework we deliberately do not use. Recommendation: in-app list (b) for all protocols. It is the same list as on the desktop and needs no GMS.
- **macOS native route picker alternative.** Embed `AVRoutePickerView` through a small Objective-C++ shim to give AirPlay as a bonus on macOS only. It controls system audio routing, not our remote renderers, so it would sit beside our picker as "System output". Not in S1. Low value because the macOS menu bar sound output already offers AirPlay devices (**from memory**).

## 5. Android specifics

- UPnP discovery is multicast UDP. Android's `WifiManager.MulticastLock` is needed to receive multicast on many devices, with the `CHANGE_WIFI_MULTICAST_STATE` permission (**from memory**). The lock is held only while the picker is open.
- The local-network and nearby-device permission flow in Cast design 4.4 covers SSDP too; the same unresolved questions apply (Android 17 `ACCESS_LOCAL_NETWORK`, **unverified**, from search summaries). One permission request for both protocols.
- Polling every 2 s while the screen is off: a foreground service is already running; battery impact measured in S2.
- Plain-HTTP cleartext: our own SOAP POST to a speaker is cleartext HTTP on the LAN; Android's cleartext-traffic policy for a target SDK of 28 or higher blocks it by default unless allowed in the network security config (**from memory**); the `:core` process needs a network security config permitting cleartext to LAN addresses. Same issue for the Cast design's none, since Cast uses TLS on 8009.

## 6. Legal and branding (not legal conclusions)

- Use "Sonos" only as the name of the speaker the user owns, in plain text, as the device itself reports it. No Sonos logo, no "Works with Sonos" wording (Sonos has a certification program, **from the Connection Security page** mentioning "certified" integrations only via community; I did not read the program terms) and a plain statement in the README: "Oriel is not affiliated with Sonos."
- We use no Sonos developer API, account, SDK or credential, so I do not expect their developer terms to be involved. Whether controlling a speaker over its undocumented UPnP interface is covered by any Sonos product terms I did not research and do not answer. The maintainer decides after reading the Sonos terms of service once before the first release with the feature.
- "DLNA" and "AirPlay" are trademarks of others; do not use them as feature names or logos; "UPnP speakers" and "Chromecast" device names as reported by the device are the policy, together with the Cast design's rule on "Google Cast".
- Add the trademark lines to `THIRD-PARTY-NOTICES.md` or the README only when the feature is mentioned there. No new software licence rows for the UPnP side (own code; Qt Network and XML are already Qt).

## 7. Testing, risks, decisions, phases

### 7.1 Open questions for S0

1. Does `SetAVTransportURI` with the plain public session URL and DIDL metadata play on the maintainer's Sonos models: an mp3 and an m4b? What does the speaker answer for `.m4b`?
2. Does `Seek REL_TIME` work on a 600 MB file within 5 s, before the first `Play`, and while playing?
3. What is the actual `Speed` allowed list, and does Sonos reject `Play` with another value?
4. Does the public route answer `HEAD` and `Range` as Sonos wants?
5. Do the Sonos units answer on port 1400 with the Authentication setting off and on? Which firmware and S1 or S2 are they?
6. Exact transport state names, and what a finished track looks like.
7. Ungrouped speakers: what `GetZoneGroupState` returns; is a speaker's own UDN its coordinator.
8. Does a hostname that resolves only on the local DNS work from a Sonos?
9. A generic UPnP renderer, if the maintainer or the CI can borrow one (a TV or an open-source renderer such as `gmrender-resurrect`, which I know from memory but did not check): does the `Speed` list differ?

### 7.2 Fake UPnP renderer and tests

- `tests/renderer/fake_upnp_renderer.*`: an HTTP server on `QTcpServer` serving `device_description.xml`, the SCPD files and the SOAP control URLs of AVTransport, RenderingControl and (for the Sonos profile) a ZoneGroupTopology stub; an SSDP responder on a loopback test socket; scripted behaviours: normal play with `RelTime` advancing, 701 on seek, a speed list of `1` only versus a wider list, transport turning STOPPED externally, `CurrentURI` replaced by someone else, a dropped connection, a slow `SetAVTransportURI`, SOAP faults with error codes (800, 701, 714). It fetches the media URL itself with `Range`, asserts it has no `token=` or `Authorization` anywhere (the wire test from Cast design 6.7).
- The fake is built from the service descriptions the real units return in S0 (saved as fixtures), not from imagination; the fixtures are the maintainer's own speakers' XML, checked for serial numbers and addresses before they are committed.
- Unit tests: SOAP envelope encode and decode; DIDL-Lite builder; `hh:mm:ss` conversion; SSDP response parser; capability derivation from SCPD; poll-and-interpolate with the injected clock; `RemoteRendererOutput` against the fake with `PlayerController`: listened time with an external pause, speaker disappears mid-book, session reopen rebind, sleep timer end-of-chapter, speed pinned to 1.0 with the UI flag.
- PyChromecast-style oracle: for UPnP, an optional check against `SoCo` (Python, which I know from memory and found cited above) to compare our SOAP calls; not required.

### 7.3 Real-device checklist (maintainer, each item yes or no)

1. Each Sonos appears in the picker within 5 s; add by IP works. Note model, S1 or S2, software version, and whether Authentication is off.
2. Cast an mp3 book and an m4b book: first sound within 5 s, position correct on the scrubber.
3. Pause, play, seek forward and back, 30 s skips, chapter next and previous.
4. Speed control is disabled with the label; playing a book stored at 1.5x starts at 1.0x on the Sonos and returns to 1.5x on the phone.
5. Volume slider moves the Sonos volume.
6. Sleep timer 1 minute pauses.
7. Hand back to this device at the exact position and again to the Sonos.
8. Pause from the Sonos app: Oriel shows paused and listened time stops. Start something else from the Sonos app: Oriel shows "taken over" and returns to this device paused.
9. Switch off the Sonos at the wall mid-book: Oriel pauses locally with a message, server position within 20 s of the truth.
10. A multi-file mp3 book: gap length at the file change (S3: with `SetNext`).
11. The same book on the JBL Chromecast: speed works there, the picker explains the difference.
12. Turn on the Sonos Authentication setting: report what breaks (S0 and S3).
13. Later, if two Sonos are grouped, and if two are paired: control from the group's coordinator and from a member.
14. Android (S2): screen off for an hour, swipe away, phone call.

### 7.4 Risks

| Risk | Likelihood | Effect | Mitigation |
|---|---|---|---|
| Sonos removes or locks UPnP control in a firmware or app update | medium over years | Sonos support stops | Isolated in `UpnpAvProtocol` and the Sonos profile; Sonos is a best-effort device; track community projects (SoCo and others) as a canary |
| Sonos Authentication setting enabled by a user | low | control refused | Detect the failure pattern, show the hint |
| `.m4b` or `Seek` behave badly on Sonos (500 MB file, no TOC) | medium | no seeking or no playback | S0 decides; fallback is "may not play" label and a format warning; server-side re-encode is out of scope |
| Speed not available frustrates users | certain | feature gap | Honest label; Chromecast and local keep speed |
| Position error up to 1 s plus polling drift | certain | scrubber coarser, bookmark taken 1 s off | Interpolate; document |
| Local DNS names unresolved by the speaker | medium | LOAD fails | "use the IP" hint |
| Android multicast and local-network rules | medium | discovery blocked on some phones | Add by IP; S2 reads the full pages |
| AirPlay expectation | medium | user asks | Section 2.2 text in the docs |

### 7.5 Open decisions (recommendations)

1. **Accept unofficial UPnP for Sonos?** Recommend yes, isolated and labelled best effort; the alternative (cloud Control API) needs credentials we cannot ship.
2. **Speed on Sonos.** Recommend disable with an explanation; reject the ffmpeg relay.
3. **AirPlay.** Recommend skip in the app; rely on the OS route picker on macOS and iOS; revisit only if Apple publishes a sender API.
4. **Generic UPnP in v1 or Sonos only.** Recommend generic with the Sonos profile, labelled "Other speaker (UPnP)" and beta, because the code is the same; acceptance only on Sonos.
5. **Polling or events.** Recommend polling in v1; events optional in S3, desktop only.
6. **Android picker.** Recommend the in-app list over the system picker.

### 7.6 Phases

| Phase | Work | Days |
|---|---|---|
| S0 | SOAP client, SSDP, a one-page CLI, run on each Sonos, fixtures saved, answers to 7.1, update this document | 2-3 |
| S1 | `RendererProtocol` extraction (2-3, or inside C1), `SsdpDiscovery` and device description (2-3), `UpnpAvProtocol` with Sonos profile (3-4), fake renderer and tests (2-3), capability flags in IPC and QML (1-2) | 10-14 |
| S2 | multicast lock and permission (2), cleartext policy and discovery in `:core` (1-2), in-app sheet (1), polling and battery check (1-2), real-device hour (0-1) | 5-8 |
| S3 | `SetNext` gapless (1-2), group/coordinator (1-2), optional events (1-2), error texts and the Authentication hint (0-1) | 4-7 |

## 8. What I could not verify

- Everything on real Sonos hardware: playback, seeking, the m4b, the Authentication setting's effect, S1 or S2 behaviour of the maintainer's units.
- Any official Sonos statement on UPnP support or deprecation; the status of a Sonos local REST API and whether partners only; the `loadStreamUrl` page; the `1443/api` endpoint.
- The AVTransport specification text (the PDF fetch returned binary data): `Speed` allowed values, seek modes, state names, `GetCurrentTransportActions`, `ConnectionManager` details are partly from memory.
- `RenderingControl` and `ZoneGroupTopology` action names and Sonos volume range (from memory).
- The Apple `AVRoutePickerView` page (returned only a title) and the Android MediaRouter overview (404); their claims here are from memory.
- Licences of `pyatv`, `upnp-lib-qt`, libupnp and Platinum.
- Whether Sonos plays Opus; whether `.m4b` plays; Sonos's HTTPS trust store; Sonos DNS behaviour.
- Legal reading of any Sonos, Apple, DLNA or Google terms.

## 9. Sources (fetched or searched 2026-12-18; no page showed a date)

- Sonos communication notes (SSDP, port 1400, SOAP, device description, secure endpoint): `https://svrooij.github.io/sonos-api-docs/sonos-communication.html` (community)
- Sonos AVTransport service as scraped from a speaker (actions, `Speed`, seek units, coordinator errors): `https://sonos.svrooij.io/services/av-transport` (community)
- Sonos forum, "UPnP, S2 and Control API on the LAN" (2020 to 2021): `https://en.community.sonos.com/smart-home-integrations-229108/upnp-s2-and-control-api-on-the-lan-6840238/index2.html` (community)
- Sonos supported audio formats (developer): `https://docs.sonos.com/docs/supported-audio-formats`; (support): `https://support.sonos.com/en/article/supported-audio-formats-for-sonos-music-library`
- Sonos streaming basics (range, content length, HEAD): `https://docs.sonos.com/docs/streaming-basics`
- Sonos Connection Security, Authentication setting: `https://support.sonos.com/en/article/adjust-connection-security-settings`
- Sonos Control API, audioClip, cloud queue (search results only): `https://docs.sonos.com/reference/audioclip`, `https://docs.sonos.com/docs/cloud-queue-play-audio`, `https://docs.sonos.com/docs/control`
- Sonos forum, "where is the LAN API documented": `https://en.community.sonos.com/advanced-setups-229133/where-is-the-lan-api-documented-6930288` (community, search summary)
- SoCo mailing list and pull request 443, the `x-rincon-mp3radio` prefix: `https://groups.google.com/g/python-soco/c/kMMvXNKDu9U`, `https://github.com/SoCo/SoCo/pull/443` (community, search summary)
- Home Assistant thread on Sonos UPnP error 714 with an audiobook server: `https://community.home-assistant.io/t/sonos-upnp-error-714-received-illegal-mime-type/763320` (community, snippet)
- Jellyfin forum on seeking transcoded music on Sonos: `https://forum.jellyfin.org/t-seeking-transcoded-music-on-sonos-speakers` (community, snippet)
- UPnP AV AVTransport: ISO/IEC 29341-3-10 listings and `https://openconnectivity.org/wp-content/uploads/2015/11/UPnP-av-AVTransport-v3-Service.pdf` (could not be read as text)
- AirPlay: `https://openairplay.github.io/airplay-spec`, openairplay `airplay2-receiver` README, PyPI `pyatv` (search results)
- Apple `AVRoutePickerView`: `https://developer.apple.com/documentation/avkit/avroutepickerview` (title only)
- Qt UPnP and SSDP libraries: `https://github.com/ptstream/QtUPnP`, `https://lxr.kde.org/source/libraries/upnp-lib-qt/README.md` (search results)
- The Cast design: `docs/cast-design.md`
