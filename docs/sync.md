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

## The server marker

The rule above moves a paused book on its own. The marker covers what it leaves alone: a book that is **playing here** (the other device's position is only kept as the alternate), a pull that arrived after the user already pressed Play, or a book the user kept at its own place. The progress bar of the loaded book shows a small flag at the position **the server holds** when that is 30 s or more from the position here (it hides again under 15 s, so it does not blink at the edge). Click, tap or Space on it seeks there: a normal seek, reported to the server, with the usual "Jumped from ..., Undo" for jumps over 90 s. The tooltip and the accessible name say where and, when the socket told us, from which device: "Server is at 3:12:05 (Phone). Tap to jump there".

How the core decides (`OrielCore::applyRemoteProgress`, `PlayerController::serverPositionSec`):

- Every position that arrives from the server for a book (socket, pull) is remembered per book, in memory, as what the server holds. A book that loads takes its entry.
- It is **cleared** when this device took the server's position (the parked book followed, or the queue adopted it), when this device's own position is the later one and goes up (`KeptLocal`), when our own sync or the echo of it reaches the server (`sessionSynced`, `positionUploaded`, the socket echo of our session): the server holds our position then, so there is nothing to jump to. The 15 s sync of a book that plays here therefore ends the marker; the position it replaced stays as the 7-day alternate (the "Kept this device's position" notice).
- The preference "Show where the server is on the progress bar" (`Prefs.showServerMarker`, on by default, desktop Settings > Playback and the phone's Settings) only decides whether the flag is drawn: off, it is not visible, not focusable and not announced; the core keeps tracking.
- Only the loaded book is ever shown. On the phone the UI process mirrors `serverPositionSec` and `serverDevice` from the core (`docs/mobile/ipc-protocol.md`); with the chapter scale on, a marker outside the chapter sits on the near edge of the track.

## Marking a book finished (an explicit user action)

"Mark as finished" and "Mark as not finished" (what the Audiobookshelf web app calls mark as read) are the one place where the user states the result instead of the app measuring it, so they do not go through the baseline rule: **the user's choice wins over whatever older state the server still holds**, until the server has it.

On the phone the way to do it is a long press on the book tile (library, Home shelves), which opens the book sheet with "Mark as finished / not finished" and the Undo notice; screen readers reach the same sheet through the tile's "More actions" element. Now Playing has no Finished button, because it was too easy to hit by accident.

What happens (`LibraryModel::markFinished`, `OrielCore::onFinishedRequested`, `src/api/finished_marks.*`):

1. The library entry changes at once (the tile shows the check, the Continue shelves and the series counts follow, the "Finished" / "Not finished" filters re-evaluate). Finishing sets progress to 1 (audio) and reading progress to 1 (ebook). "Not finished" **keeps the position**: an Undo puts back exactly what the mark replaced; a position at the very end (99 % or more, e.g. a book that was listened to the end) starts again from 0, since "not finished" at 100 % would still read as done.
2. The request is written to `finished-marks.json` (item ids, the flag, the position to hold) and sent: `PATCH /api/me/progress/{itemId}` with `isFinished` plus the position (`currentTime`, `progress`, `duration` for audio; `ebookProgress` for reading). A merged audiobook + ebook entry owes one PATCH per item (two ids), a single item with both formats one PATCH with both. `AbsClient::patchFinished` reports `finishedDelivered` or `finishedFailed(retry)`.
3. Offline or a server error keeps the mark queued: it is retried when the network is regained, at sign-in and every 60 s (the same triggers as the position queues, `syncFinishedMarks()` runs next to `syncPendingEbookPositions()`). A trigger that arrives while a PATCH for the same item is unanswered is remembered and repeated when that attempt fails, so a regained network is never swallowed by a send that was about to fail. A refusal that will not change (404) drops the mark and the server's state returns at the next pull. The queue survives a restart.
4. While a mark is unsent, and for 15 s after the server accepted it (`FinishedMarks::kGraceMs`), every server row for that book (socket `user_item_progress_updated`, `user_updated`, a catch-up pull, the first `/api/me` of a library refresh) is ignored by `OrielCore::applyRemoteProgress`, and a library refresh re-applies the mark on top of the fresh list (`reapplyFinishedMarks`). So an echo of the older row cannot flip the check back; our own PATCH echoes with the new value and agrees.
5. The audio position queue (`AudioPendingStore`) is set to the position the mark holds (`adopt`: baseline and position, no longer dirty), so a position recorded offline before the mark is not uploaded over it; an ebook position that was still queued gets the same finished flag. A book that is playing here is paused when it is marked finished.

The Undo of every mark is another mark in the other direction (a snackbar on the phone, the notice bar on the desktop). Not covered: marking several books at once from a selection (there is no selection mode); the series button marks every volume of the series, after a confirmation that names the count.

## Sync now

The cached library (`catalog.json`) refreshes at launch and at sign-in only, so a renamed title or series does not show until the next start. Settings, "Sync", "Sync Now" (and Ctrl+R / Cmd+R, or F5, from anywhere in the window) runs one pass on demand; on the phone the same pass starts from Home, Library and Settings (below): `SyncNow` (`src/app/sync_now.*`, published to QML as `sync`) does

1. push: `AudioPositionSync::syncAll()` and `syncPendingEbookPositions()` (the queue of section 3, now),
2. pull: `OrielCore::catchUp("manual")`, the same batched `GET /api/me` and baseline rule as a regained network,
3. library: `LibraryCatalog::refresh()` (libraries, then the items of the current one).

State for the UI: `state` is `idle`, `syncing`, `synced` (with `lastSyncedMs`) or `error` (with `error`; Settings then shows Retry). A pass ends when the library and the pull answered and every queued book settled; a failed pull or library fetch ends it with the server's error, and so does a book still queued afterwards. Off the Settings page the shortcut shows the result as a one-line notice. A second request while one runs is ignored. Nothing is written to the server except the progress that was already queued.

### On the phone

The Qt core lives in the `:core` process, the UI in another, so the UI does not own a `SyncNow`: the core's one `SyncNow` is mirrored over the IPC (`docs/mobile/ipc-protocol.md`, object `sync`: properties `state`, `busy`, `lastSyncedMs`, `error`; command `syncNow`) and the UI process publishes the proxy (`RemoteSync`) to QML under the same name, `sync`. Because the pass runs in the core, it is the same pass whichever UI (or none) asked, and every connected UI shows the same state. The proxy goes to `syncing` at once when asked (so the control reacts before the round trip); the core always answers the command with its real state, also when that equals the last one it pushed (a signed-out core says "Sign in to sync." every time).

Where it starts (`MobileWindow.syncNow()`, which every control calls):

| Control | Notes |
|---|---|
| Home, top bar button "Sync now" (disabled and "Syncing" while it runs) | the accessible way; replaces the old refresh button |
| Pull down on Home, and on the Library tab (grid and list) | a touch shortcut only (pull past 80 px and let go). Not inside a series or author page: it syncs the whole library. |
| Settings, "Sync, Sync now" row | shows the state as its value: "Syncing…", "Synced just now (12:04)", "Last synced at 12:04", "Sync failed: <reason>" (the row then reads "Retry sync") |

The result is announced with the notice bar ("Synced just now", or "Sync failed: <reason>" with a **Retry** action) when the pass was started from Home or Library; from Settings the row itself is the status. A window without a `sync` object (a core older than this feature, the mocks) falls back to the previous library refresh on Home and hides the Settings row and the pull on Library. There is no protocol bump: a new object and command are additive (`docs/releasing.md`). A desktop `--remote` UI that meets an older core gets `unknown object` for the command and shows it as the error ("Sync failed: unknown object") with Retry.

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

## Listening and reading

A title can exist twice on the server: an audiobook and an ebook (two items, merged into one library entry; `docs/ebook-reader.md`). Each has its own position. **Whichever format moved most recently is the truth, and the other one starts from there when you open it**: stop listening and open the ebook, and it is at the page the narrator reached; read in the restroom and press Listen, and the audio is where you stopped reading. Switch it off with Settings, "Continue between listening and reading" (on by default).

### Which format moved last (`src/api/cross_format.*`, `src/app/cross_format_service.*`)

The core keeps, per title, the last position it saw for each format and the server time it reached it (`cross-format.json` next to the other position files). Every server row (socket event, catch-up pull) and every position reached on this device goes through `observe`, with the same idea as the baseline rule above: a format only counts as **moved** when its position differs from the one seen before (audio: more than 1 s; ebook: another CFI). Another device's session sync or an unrelated `lastUpdate` bump on a row whose position did not change does not make that format look newer. Times are the server's clock (a local move is stamped with the device clock plus the measured skew). `CrossFormatPosition::decide` then says:

| Situation | Result |
|---|---|
| neither format has progress | nothing to do |
| only one has progress | that one is the truth (first time you read a book you only listened to, and the other way round) |
| both, the moves differ by more than 30 s | the later one wins; the other format is converted to it |
| both, within 30 s of each other | each keeps its own |
| the winner is finished and the other is not | each keeps its own: a finished flag is a state, not a place |
| no word map for the title | each keeps its own |
| the user pressed Undo on this adoption | not offered again until that format moves again |

Only the audio and the EPUB CFI are compared; the first time a title is seen both formats are stamped with their row's `lastUpdate`, so an unrelated bump that happened before this device first saw the title can still decide (it cannot afterwards).

### Converting (`src/reader/position_converter.*`)

The BookBridge word map (`docs/ebook-reader.md`) maps audio time to text offsets and an EPUB CFI. `PositionConverter` keeps a session of its own (word map, the EPUB the map was built from, the alignment tables) so it works for a title that is neither loaded in the player nor open in the reader. It refuses the conversion rather than guess: when the EPUB differs from the one the map was built for (`epub.sha256`), when BookBridge is not configured, and when the wanted place is in a **gap**. The tolerance is the nearest mapped point within 20 s of narration (`kNearSeconds`) or 2000 characters of text (`kNearChars`, about a page and a half); further away nothing is converted and the other format stays where it is.

### Listen

Listen, Resume, a tap on a tile (Home) and Read Along on a merged title load the book **parked** (`loadBookParked`: never starts playing, not even with auto-play on load). If the ebook position is the most current one, it is converted and the player jumps there with `adoptPosition`, paused, and the user sees "Resumed from where you stopped reading (<chapter>)" with **Undo**. Rules:

- A book that is playing is never moved. A conversion that answers after the user pressed play is dropped.
- The jump is **silent**: it is not reported to the server (no sync, no close with that position, no queue entry). Until the user plays or seeks, every report still carries the position the server holds, so an adoption nobody listens from changes nothing there, and the history does not count it as a move of the audio (so it cannot make the audio look newer than the ebook it came from). Playing from it is a normal move: the position is reported and the audio is now the most recent format.
- Undo restores the position from before, silently while it is still only an adoption, and with a normal seek if the user already listened from it. It records the decline, so the same ebook position is not offered again until the reading moves.
- Waiting for the word map and the EPUB the first time can take a few seconds; after 8 s Listen gives up and plays as before. The result is cached for the next time. No word map, a gap, no server, or a failed conversion: Listen behaves exactly as it did.
- A chapter tapped in the book page is an explicit position and is never replaced.

### Read

Read (book page, the Read tile of Now Playing, the library menu) opens the reader as before; when the audio position is the most current one it is converted and the reader shows the matching place, with "Opened where you stopped listening" and **Undo** (back to the reader's own saved place). The reader does **not save** the adopted place (no `progressChanged`, no queue entry, no server write) until the user turns a page; a reader the user already used is never moved; the same page is not an adoption.

### Where it runs

The decision and the history live in the core (`CrossFormatService`; it is the one process that sees every row), the conversion and the reader in the UI process. They talk through the `cross` object of the core IPC (`docs/mobile/ipc-protocol.md`), so the Android UI and the desktop behave the same. `qml/components/Continuity.qml` is the one place that sequences it; `win.openBook`, `BookKit.listen/read`, `openBookPlayer` and the Read tile call it.

### Play buttons

The same rule applies when you press Play on a book that is already open, wherever the button is:

- **In the app** (transport bar, mini player, Now Playing, the reader's player controls, Space): `Continuity.togglePlay()`. Pause is never intercepted. Play on a paused book whose ebook position is the most recent one (setting on, word map available, outside the 30 s tie) converts it, moves the book there silently, then plays, with the same "Resumed from where you stopped reading" notice and **Undo**. A second press while the position is being worked out is ignored; no word map, a gap, no server or 8 s without an answer play from the audio position exactly as before. The Home tiles and Listen already went through this (they park there and do not play). `win.playBook(id)` (what a "play this book" command from outside the UI maps to) does too.
- **Without a UI in the loop** (notification, headset and Bluetooth buttons, MPRIS, Android Auto's Play and "play this book"): `OrielCore::playWithContinuity()`, run by the `MediaSessionBridge` play gate for Play and for Play/Pause while paused (the Android core host calls it for "play this book" as well). The word map and the EPUB live with the reader, which is in the UI process, so the core asks the connected UI to convert (`CrossFormatService::requestAudioPosition`, IPC event `cross.convertRequest`, answered with `cross.convertAnswer`; on the desktop the in-process reader answers). The book then moves silently, no notice, and the move is logged (`continue: play button book=... resumed from the ebook position at ...`, in the persistent log on Android) before it plays. If no UI process is connected (a car connecting while the app is swiped away) there is nobody to convert: the book plays from the audio position as before. The same safety rules hold: a playing book is never moved (also when it started playing while the answer was on its way), another press while waiting is swallowed, a late answer for another book is dropped, no answer in 6 s plays as before.

### Not covered

A title whose ebook is not an EPUB (PDF) is not converted. Pressing Pause while a Play from the media buttons waits for the conversion (a few seconds at most) does nothing: the book is not playing yet.

## Accounts

The local stores belong to one `user@server` (`accounts/owner.txt`). When another account, or none, becomes current, the old account's files are moved to `accounts/<tag>/` and held; the same account signing in again gets them back. Held per account: the position queues, finished marks, cross-format state, library caches, the downloads (`index.json` and `books/`), `lastplayed.json`, reader annotations (`reader/annotations.json`) and the `offline/position/*` settings (kept as `heldOfflinePositions/<tag>/*`). At a change the player stops and every transfer is stopped before the files move, so nothing of the old account keeps running with the new account's token.

A change is crash-safe: `accounts/transition.json` (from, to, phase) is written before any file moves and removed after `owner.txt` is written. If the app died in between, the next start finishes the change from the marker, so one account's files are never filed under another's tag.

Not shown anywhere: queues held for an account that is not signed in. Settings only shows the current account's pending count. A "n changes are waiting for user@server" line is not built.

Downloads resume with `If-Range` (ETag, else Last-Modified, stored per track in the index): a file replaced on the server is fetched again from the start instead of stitched together. Free space is checked against the books already downloading too.
