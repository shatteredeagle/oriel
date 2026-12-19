# How listening and reading positions follow you between devices

The story this is built for: you listen on the laptop at home, pause, walk to the car. The phone already holds the laptop's position when you press play in the car. Later you listen offline on the phone; when the network comes back the phone's position reaches the server within seconds and the laptop shows it without reopening the book.

There are three channels. None of them polls on a timer.

## 1. The realtime socket (the live case)

Audiobookshelf has a socket.io endpoint (`/socket.io`, engine.io v4). Oriel opens one websocket per signed-in core (`src/api/realtime_client.*`, a minimal socket.io v4 client over `QWebSocket`):

1. open packet `0{sid, pingInterval, pingTimeout}`; we answer `40`; the server answers `40{sid}`;
2. we send `42["auth", <access token>]`; the server answers `42["init", ...]` (online) or `42["auth_failed"]`;
3. the server pings (`2`), we pong (`3`); if no ping arrives within interval + timeout (+2 s) the link is dead and we reconnect.

After `auth_failed` the access token is refreshed through the usual refresh flow (`POST /auth/refresh`, once) and the socket reconnects. Reconnects back off 1 s, 2 s, 4 s ... up to 60 s with 20 % jitter, and a regained network reconnects at once.

Events used (verified against ABS 2.39.0):

| Event | Sent when | Used for |
|---|---|---|
| `user_item_progress_updated {id, sessionId, deviceDescription, data:{libraryItemId, currentTime, progress, lastUpdate, isFinished, ebookLocation, ebookProgress}}` | a playback session syncs or closes (what the web app and Oriel do while listening and on pause) | the position of one book, with the device that moved it |
| `user_updated {..., mediaProgress:[...]}` | `PATCH /api/me/progress`, bookmark changes | the whole progress list (applied like a pull) |

The payloads of `user_updated` contain the user's token. Nothing from the socket is logged except book id, positions and the outcome.

On the Android phone the socket lives in the `:core` process, next to the player and the position queue. It stays up while the app is visible, something plays, or a car is connected, and closes after 10 minutes of background idleness with no playback (battery). The UI coming back, a car, or the network brings it back. On the desktop it stays up.

Measured on the live server (LAN): a `PATCH` or session sync reaches the core and is applied in 8 to 14 ms.

## 2. Catch-up pulls (what a socket cannot cover)

One batched `GET /api/me` (the whole `mediaProgress` list), applied through the same rule as a socket event. It runs

- when the network is regained or changes (QNetworkInformation on the desktop and on Android),
- when the window or the Android UI comes to the foreground,
- when Android Auto or a car connects (`CarState` in the `:core` process),
- when the socket (re)connects, for what happened while it was down,
- at sign-in and library refresh (these already fetched `/api/me`).

There is no periodic pull. On a metered connection these events are all that happens; the socket idles for free.

## 3. The upload queue (going the other way)

Positions are written to disk first (`audio-positions.json`) and uploaded:

- at once on pause, seek, stop and close (one `POST /api/session/{id}/sync` or `/close`, no debounce; measured well under 2 s on the LAN),
- when the network is regained: `syncAll()` runs from the same signal as the catch-up pull, not on the next 60 s tick,
- on sign-in and library refresh, every 60 s, and by the Android job scheduler when the process was frozen (these stay as fallbacks).

## The rule (baseline, not clocks)

Every position that arrives from the server (socket, pull, or the queue's own fetch) is judged the same way, by `AudioPendingStore::resolve`:

1. Nobody else moved it since we last agreed (server value equals our baseline): ours stands, whatever the server's `lastUpdate` says. A position we just sent comes back as an echo and is ignored.
2. Only the server moved (we have nothing unsynced): we adopt the server's position silently. Home, Resume, the browse snapshot (Android Auto) and the offline start position all update.
3. Both moved: the later one wins, compared on the server's clock with the device's clock skew corrected. The loser is kept for 7 days (`altSec`). If the two differ by more than 60 s a one-line notice is shown.

On top of that:

- If the book is the one loaded in the player and it is paused, the player moves to the new position and shows "Position updated from <device>". It does not call the server (it already holds that position).
- If the book is playing here, nothing moves under the listener. The other device's position is recorded as the alternate, and the 60 s conflict notice rules apply.
- Reading positions (EPUB CFI) follow the same idea with `EbookPendingStore::decide`; an open reader jumps to the new place, and Read Along follows because it follows the audio position.

Every decision is logged (persistent log on Android, `qInfo` on the desktop): source (`socket`, `pull`, `queue`, `login`), book id, local and server position, and the outcome. Positions that did not change are logged at debug level only.

## Timings

| Step | Time |
|---|---|
| Laptop pause to the phone's store (socket up) | the laptop's sync request plus about 10 ms |
| Phone back online to the queue uploaded | network callback plus one fetch and one PATCH: a second or two |
| Phone back online to the laptop seeing it | the above plus about 10 ms |
| Socket reconnect after a drop | 1 s, doubling to 60 s |
| Background idle before the socket closes (Android) | 10 min |

## Extra request headers (groundwork)

`OrielCore::setExtraHeaders("Name: value\n...")` stores a list of headers in the settings (`network/extraHeaders`, empty by default) and applies it to every HTTP request of the client, downloads and the websocket handshake. There is no UI yet. Not covered yet: the ExoPlayer streams (`UrlAuth.java`) and QML image loaders that use `?token=` URLs; a later Cloudflare Access feature has to add them there.
