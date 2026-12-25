# Known gaps

Honest list as of the first integration. Verified items are in the README.

## Unverified
- Windows: built and packaged in CI (installer and zip), but nobody has started the app on Windows by hand (SMTC media session, NSIS installer, build-windows.ps1). Whether the current tree passes all tests there is not known.
- Real keyboard and media-key use, real screen reader, and clicking through the UI (the pages render with real data; behaviour is tested through controllers and mock UI tests).
- Real OS keychain restore, password sign-in against a real server (only an API key was used), self-signed TLS.
- Downloads and offline playback against the real server (mock file server only).
- macOS: media keys / Control Center, signing, notarization, a bundle running against a live server.
- Volume control: the actual output level and mute on macOS and Windows, and MPRIS `Volume` from a real shell applet (tested over D-Bus only). The macOS and Windows media sessions do not show or set the volume.

## Missing or limited
- Changes held for another account on this device (after a sign-out or an account switch) are counted in Settings, "n changes are waiting for user@server"; they can only be sent by signing in as that account again. There is no button to discard or send them from here. Queues held by builds before the label was stored show "another account".
- Tooltips and dialog titles that can hold server text (book titles, series, server address) now render as plain text; the Qt style's own text elsewhere (for example text inside native Android dialogs) is not covered.
- Offline listening is queued in `audio-positions.json` and uploaded on sign-in, every 60 s and before the book starts (positions and listening time, via `POST /api/session/local`). Not built yet: the notice shown after a real two-device conflict (data is in `AudioPositionSync::conflictResolved`) and the "signed out by the server" prompt. The refresh-token success path was only tested against the mock server (the live test server has no password login available to the tests).
- A book downloaded but never played online starts offline as one chapter (no chapter list stored).
- Failed downloads retry with a back-off and stall after 15 minutes until the network changes.
- Library, Authors and Series covers load straight from the server URL (token in the URL); only MPRIS and Now Playing use the on-disk cover cache.
- Stream URLs carry `?token=`. libav logging is lowered on Unix to keep it out of stderr; not done on Windows.
- No opt-in for self-signed certificates. Both sign-in forms warn when the address is plain http.
- `AppWindow.openBook()` applies the default speed after every load, overriding the remembered last speed.
- Sidebar highlights Library while Now Playing is open.
- SortSeries ignores the series filter when ordering inside a filtered multi-series book.
- A stale position event after a track switch may briefly map to the new track (not reproduced).
- The server session stays open after a book finishes until quit.
- Sync failures: unsent listened time is now carried into the next sync (AbsClient), but an expired session (404) is reopened automatically; a revoked token (401) keeps playback and the queue working, and the session now ends in memory with "Your session expired. Sign in again." once the refresh is refused (R2-7).
- Gateway WAF rate limiting is not installed: Cloudflare's free plan allows one rate-limit rule and it is already used by another service. The Worker's own limiter is the only throttle. `/admin/*` is blocked on the gateway host by a WAF rule (for example `gateway.example.com/admin/*`).

## Release blockers
- The Android icon is now an adaptive icon with a themed (monochrome) layer drawn from the logo, but the logo itself is still the placeholder headphones. Bundle id `org.oriel.client` is the chosen id.
- Licence texts and the source offer are wired into the AppImage, dmg and Windows packages and compiled into the Android app (`docs/licensing.md`); the Windows wiring ran only in CI and nobody has opened the packages on those systems, and the Android and iOS dependency lists are only partly verified.
- Code signing on all platforms.
