# Core IPC protocol (version 1)

How the UI process talks to the headless core (`OrielCore`) when they are different processes: the Android UI against the playback service, and `oriel --remote` against `oriel --core` on the desktop. Implemented in `src/app/remote/` (`CoreServer` in the core process, `CoreClient` and its proxies in the UI process). Contract tests: `tests/remote/tst_remote.cpp` (`ctest -R remote_`). Design context: `android-design.md` sections 15.4 and 15.6.

## Transport

`QLocalServer` / `QLocalSocket` (a Unix socket in the temp dir on the desktop, in the app-private area on Android; user-only access). Frames are a 4 byte big-endian length followed by one compact UTF-8 JSON object, at most 64 MiB. The server accepts any number of clients; every client gets the full state and then the changes.

Why not Qt Remote Objects, which A0 proved builds and syncs a property on Android 6.12.1:

- The UI must see `LibraryModel`, the chapter, bookmark and download lists as ordinary `QAbstractItemModel`s with today's role names. A Remote Objects model replica is lazy and asynchronous (cells arrive after the first `data()` call), is not a `QAbstractItemModel` itself, and cannot carry the model's own properties and invokables (search text, sort, filters, `isEbookOnly`, `indexOfBook`). Those are called synchronously from QML, so the UI replicates the data and runs them locally instead.
- Visibility-gated 4 Hz position, a version handshake, token-on-request and a command whitelist are protocol rules; on Remote Objects each would be a hand-written wrapper source anyway.
- One socket and one codec are easier to test with a raw peer (the tests assert what is, and is not, on the wire).

Cost accepted: about 600 lines of codec and proxies that Remote Objects would partly generate.

## Handshake and versions

1. Client sends `hello {proto, minProto, visible, app}`: `proto` is the highest version it speaks, `minProto` the lowest it accepts, `visible` whether its window is shown.
2. Server answers `welcome {proto, epoch, writer}` or `reject {reason:"version", proto, minProto}` and closes. The session runs at `min(client.proto, server.proto)` when that is at least `max(client.minProto, server.minProto)`. Anything before `hello` drops the connection.
3. The server then sends the full state (every property, the rows of every model, the book list) and `synced`. The client treats itself as connected from `synced` on.

`epoch` is random per `CoreServer`. A client that sees a different epoch than on its last connection has met a restarted core: it resets every proxy to empty, then applies the new state, and emits `coreRestarted`. Same epoch (the UI reconnected to a live core): the new state simply overwrites.

Compatibility: adding an optional field or a new message type does not bump the version (unknown messages and fields are ignored). Changing the meaning of a property or command, or removing one, bumps `kProtocol`; keep `kMinProtocol` there as long as the old shape is still served.

## Server to client

| `t` | Fields | Meaning |
|---|---|---|
| `props` | `o` object, `p` {name: value} | changed properties of `player`, `session`, `downloads` or `catalog` (full list below) |
| `rows` | `m` model, `op:"reset"` with `roles`, `rows`; or `op:"update"` with `at:[{r, v}]` | rows are arrays in `roles` order. `update` only when the row count and roles are unchanged |
| `books` | `op:"reset"` with `books`; or `op:"progress"` with `items:[{id, prog, fin, eprog}]` | the unfiltered library. Progress-only changes (the player syncing) do not reset the UI's model |
| `detail` | `id`, `ok`, `d` | the answer to `library.itemDetail`: `d` is `{description, chapters:[{title,startSec,endSec}]}`; `ok:false` when the fetch failed (the UI may ask again). Sent to every client that is connected (the first to ask pays for the fetch, the core caches it) |
| `event` | `o:"player"`, `n:"seeked"` or `"bookFinished"`, `a`; or `o:"cross"`, `n:"resolved"`, `a:[tag, result]`; or `o:"cross"`, `n:"convertRequest"`, `a:[tag, bookId, cfi]` | the signals that are not properties. `cross.resolved` answers `cross.resolve(bookId, tag)` (sent to every client; the tag says whose it is). `cross.convertRequest` asks a UI to convert an ebook position into an audio position for a media button the core received (tags start with `core:`); the first `cross.convertAnswer` wins |
| `token` | `id`, `token` | the answer to `getToken` |
| `tokenChanged` | | the token changed (sign in or out, refresh): ask again |
| `result` | `id`, `ok`, `error` | the outcome of a `call` or `set` that carried an `id` |
| `synced`, `bye`, `pong` | | |

Property values are JSON scalars. URLs are strings and never contain `token=` (the core strips it; the client puts the token it asked for back on `http(s)` URLs).

Objects and properties (the QML-visible ones of today's objects, same names). The lists below say what each proxy mirrors; "settable" properties are the whitelist for `set`:

- `player`: hasBook, title, author, narrator, coverUrl, chapterTitle, chapterIndex, chapterCount, positionSec (hot), durationSec, chapterStartSec, chapterEndSec, rate, volume, muted, playing, buffering, sleepRemainingSec, error, loading, bookId, defaultSleepMinutes, headsetMode, skipBackSec, skipForwardSec, pauseOnUnplug, defaultRate, serverPositionSec, serverDevice (the server marker: -1 when not drawn, see docs/sync.md). Models `chapters` (title, startSec, endSec, index) and `bookmarks` (title, timeSec, createdAt).
- `session`: serverUrl, username, loggedIn, error, busy, currentLibraryId. Model `libraries` (id, name).
- `downloads`: count, totalBytes, activeCount, revision, cacheBytes, cacheLimitMB, freeBytes, deviceBytes, wifiOnly, waitingForWifi. Model `downloads` (hot; bookId, title, author, coverUrl, sizeBytes, progress, status (queued, downloading, paused, done, failed), itemId, isEbook, error).
- `catalog`: currentLibraryId, currentLibraryName, currentIndex, loading, error, fromCache, preferredLibraryId.
- `cross` (continue between listening and reading, `docs/sync.md`): enabled. Settable: enabled (stored by the core as `sync/continueBetweenFormats`, default true).
- `cast` (Chromecast, `docs/cast-design.md`; present only when the core was built with casting): available, discoveryAvailable, discovering, state (`idle` | `connecting` | `connected` | `reconnecting`), deviceName, deviceId, error. Read-only. Model `castDevices` (id, name, model, host). No command carries a URL.
- `sync` (Sync now, `docs/sync.md`): state (`idle` | `syncing` | `synced` | `error`), busy, lastSyncedMs (0 when none yet), error. Read-only.
- `library` (no mirrored properties): the replicated `LibraryModel` also exposes `loading` and `error` (taken from `catalog.loading` / `catalog.error`, so they match in both processes), `refresh()`, `itemDetail(bookId)` / `itemDetailReady(bookId)` and the role `lastUpdate`. See "The library object" below.
- The book list is not a property: it is the `books` stream, and the UI feeds a real `LibraryModel` with it. Rows, roles, `get`-style helpers (`indexOfBook`, `isEbookOnly`, `ebookItemIdOf`), the series and author groups and search/sort/filter are therefore identical to the in-process model, and the search box and sort order are UI state (per window, no round trip). Library search (`catalog.search`) runs on the same replicated books.

## Client to server

| `t` | Fields | Meaning |
|---|---|---|
| `hello` | see above | |
| `visible` | `v` | the window is shown or hidden; also valid for a client that stays connected in the background |
| `call` | `id`, `o`, `m`, `a` | invoke a whitelisted command |
| `set` | `id`, `o`, `p`, `v` | write a whitelisted property |
| `getToken` | `id` | ask for the auth token (empty unless the core is the writer and signed in) |
| `unauthorized` | | the UI got a 401 from the server; the core re-checks and refreshes or drops the token |
| `ping` | | |

Commands (everything else is refused with `ok:false`, counted, and changes nothing):

- `library`: itemDetail(bookId) (answered with a `detail` message), refresh (reloads the catalog; also forgets cached details), markFinished(bookId, finished) (the user's "Mark as finished / not finished": the core changes the entry, queues the request and sends it; docs/sync.md). The UI's replicated model shows the change at once and sends the command.
- `player`: loadBook, loadBookParked (loads and never plays, even where `loadBook` from a UI starts playing), togglePlay, play, pause, seek, skip, setRate, toggleMute, nextChapter, prevChapter, seekToChapter, startSleep, startSleepEndOfChapter, cancelSleep, addBookmark, removeBookmark, renameBookmark, stop, adoptPosition(sec) (move a paused book without telling the server; refused while it plays), undoAdoption(prevSec). Settable: volume, muted, defaultSleepMinutes, headsetMode, skipBackSec, skipForwardSec, pauseOnUnplug, defaultRate.
- `session`: login(url, user, password), logout, restore, selectLibrary. The password crosses the local socket once, in memory; it is never stored by the UI process.
- `catalog`: refresh, selectLibrary, selectIndex, reloadItems. Settable: preferredLibraryId.
- `cross`: resolve(bookId, tag) (answered with the `cross.resolved` event: `{winner, convert, margin, audioSec, ebookLocation, reason}`), decline(bookId, winner) (the user undid an adoption), convertAnswer(tag, ok, sec, chapter) (the answer to a `convertRequest`; unknown tags are ignored). Settable: enabled. The history behind it (`noteLocalAudio`, `noteLocalEbook`, the store) is not reachable from a UI: the core learns every position from the server rows and from what it plays itself.
- `cast`: startDiscovery, stopDiscovery, connectDevice(id), connectHost(ip), stopCasting, clearError. The device list only ever contains what discovery found; connectHost accepts a literal IP address only.
- `sync`: syncNow (a pass in the core; ignored while one runs; the core answers with the new state even when it equals the last one pushed).
- `downloads`: download, cancel, pause, resume, pauseAll, retryFailed, remove, removeAll, clearCache. Settable: cacheLimitMB, wifiOnly.

Not on the whitelist, on purpose: `waitingForWifi`, `freeBytes`, `deviceBytes` (derived), `PlayerController::audioBecomingNoisy` and `mediaNext` / `mediaPrevious` (they belong to the core's own audio output and media session).

A settable property written while the UI is not connected is not lost: the newest value per property is sent right after the next `synced`. A `set` that the core refuses or clamps (for example `headsetMode:"bogus"`) is answered with the property's real value, so an optimistic UI value does not stick.

There is deliberately no command for audio progress, session sync or close, `LibraryModel::updateProgress`, token refresh or any `AbsClient` call. Playing, seeking and stopping make the core (the single writer) sync, as they do in-process.

## The library object

`library` is the same API in the core process and in a UI process (the QML does not know which it has):

| Member | Meaning |
|---|---|
| `loading`, `error` | the catalog's state while it loads the libraries and items; `error` is the last failure text, empty when fine |
| `refresh()` | reload the catalog (pull to refresh, "Try again"); clears cached details |
| `itemDetail(bookId)` | `{description, chapters:[{title,startSec,endSec}]}` from the cache, else `null` and a fetch (`GET /api/items/<id>?expanded=1`); `itemDetailReady(bookId)` follows. One request per book in flight; `itemDetailFailed(bookId)` lets it be asked again |
| role `lastUpdate` | ms since epoch (server clock) of the last progress change, 0 = never opened. The core sets it from the server's progress when the catalog loads, and to "now" when a book starts, pauses or ends playing; it travels in the progress-only `books` message (`upd`), so the replica does not reset |

In the UI process these are signals on the replicated `LibraryModel` that `CoreClient` turns into `library` commands, so the code path in the QML is one.

## Settings applied by the core

The phone's Settings page keeps its values in the QML `Prefs` store and `MobileWindow.applyBackendSettings()` writes them to the objects below on start and on every change. The core keeps them in its own `QSettings` (the same store as `player/rate`), so they hold with no UI running. Defaults are those of the core when nothing was written.

| Property (object) | QSettings key | Default | Effect |
|---|---|---|---|
| `player.headsetMode` `"skip"`\|`"chapter"` | `player/headsetMode` | `chapter` (desktop MPRIS); `skip` in the Android service core | what the next / previous media buttons do (`PlayerController::mediaNext/mediaPrevious`, used by `MediaSessionBridge`) |
| `player.skipBackSec`, `skipForwardSec` | `player/skipBackSec`, `player/skipForwardSec` | 15, 30 | seconds for those buttons in skip mode |
| `player.pauseOnUnplug` | `player/pauseOnUnplug` | true | `PlayerController::audioBecomingNoisy()` (called by an audio output that sees the route change) pauses when on |
| `player.defaultRate` | `player/defaultRate` | 0 (off) | a book starts at this speed instead of the last used one |
| `player.defaultSleepMinutes` | `player/sleepMinutes` | 30 | already existed |
| `downloads.wifiOnly` | `downloads/wifiOnly` | true | downloads wait while `INetworkMonitor::metered()` (a hold in `DownloadManager`: running books go back to Queued, no new ones start); `downloads.waitingForWifi` is true while that holds something back. The desktop monitor is never metered |

## Position and visibility

`positionSec` and the downloads list are "hot": sent only to clients that reported `visible:true`, at most every 250 ms each (4 Hz), and only when the value changed. When a client becomes visible it gets the current values immediately. A hidden client receives no position frames at all (asserted by the tests on a raw socket); every other property is still delivered, so a notification or an Auto head unit never needs the UI to be shown. The core stays correct with no client at all.

What the reader needs for Read Along is exactly `player.bookId`, `player.chapters` (title, startSec), `player.positionSec` (4 Hz is enough for the sentence highlight; the reader interpolates) and the `seek` command. `RemoteAppContext` (`remote_app_context.cpp`) wires the reader from these; the reader itself stays in the UI process.

## Reconnection

- The UI process may start before the core, or the core may restart: the client retries with a growing delay (250 ms to 2 s) until `stop()`. Proxies are never recreated; they keep identity and QML bindings.
- While disconnected the proxies keep their last values (the UI does not flash a login screen during a service restart) and `connected` is false. Commands are dropped with a warning, not queued: replaying a stale "seek" or "play" later would be wrong.
- On reconnect the state is replaced as described under the handshake. A restarted core that is signed out shows as signed out.
- A version mismatch is final until the UI is restarted or `start()` is called again: `versionMismatch(coreProto, coreMinProto)` is emitted and no reconnect loop runs.
- A malformed frame or an oversized length drops that connection only.
- The UI going away needs nothing from the core: a closed socket just removes the client and its visibility vote.

## Security notes

The socket is user-only. The token is never in pushed state, in cover URLs on the wire or in logs; it is held in the UI process memory only, to put `?token=` on image URLs and to let the UI's own `AbsClient` read ebooks. The UI reports a 401 instead of refreshing, so the refresh token stays with the core.
