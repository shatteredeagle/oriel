# Audiobookshelf API notes (what abp_api relies on)

Sources: https://api.audiobookshelf.org (docs say they are no longer maintained; shapes below were cross-checked
against `fixtures/library-items.json`, a synthetic library with the same shape as a real reply) and advplyr/audiobookshelf behaviour.
VERIFIED-LIVE means exercised against a real Audiobookshelf server (for example `https://abs.example.com`, about 100 book items, one library) on 2026-12-17 by `tests/api/tst_live.cpp`
and by hand with curl; UNVERIFIED means only the mock server and docs back it.

## Build and test
    cmake -S tests/api/standalone -B build/api -G Ninja
    nice -n 19 ionice -c3 cmake --build build/api -j2
    ctest --test-dir build/api --output-on-failure
Live smoke test (skipped otherwise): `ABP_LIVE_URL=https://host ABP_LIVE_TOKEN_FILE=/path/token ctest --test-dir build/api -R live`.
The token file contains only the token. The live test runs a full scripted session (ping, libraries, items, detail, cover, play session,
a 4 KB range read of the audio with the resolved URL, two syncs, close, a bookmark create/delete). It records the user's progress first and,
in `cleanupTestCase`, deletes every progress entry it created (`DELETE /api/me/progress/{id}`) and asserts none is left.

## Auth
- `POST /login` body `{"username","password"}` (no auth header). Response `{"user":{"id","username","type","token","mediaProgress":[...]},"userDefaultLibraryId","serverSettings","Source"}`. Wrong credentials: HTTP 401, plain-text body.
- Every other `/api/*` call: `Authorization: Bearer <token>`. 401/403 -> `requestFailed(..., authFailed=true)`.
- `GET /ping` -> `{"success":true}`, unauthenticated.
- The token is held only in memory in `AbsClient`; the OS keychain (QtKeychain, service `oriel`, key `<user>@<serverUrl>`) holds it between runs. QSettings holds only `server/url` and `server/username`. Error strings are passed through `AbsClient::scrub()`; no code path logs requests or URLs.

## Token on stream and cover URLs (VERIFIED-LIVE)
Qt Quick `Image` and audio backends cannot send headers, so URLs we hand out carry `?token=<token>`. Live results for a 4096-byte `Range` read of a track:
header `Authorization: Bearer` -> 206; `?token=` -> 206; neither -> 401. Cover: both forms -> 200 `image/webp`. So both work; URLs for QML/audio use the query, our own requests (`fetchCover`, API calls) use the header.
- Cover: `GET /api/items/{id}/cover?width=N` (`width`, `height`, `format`, `raw=1`).
- Track: this server (current ABS) returns `contentUrl` = `/api/items/{id}/file/{ino}` in both `GET /api/items/{id}?expanded=1` (`media.tracks`) and the play response (`audioTracks`), not `/public/session/...`. We resolve it against the server URL (keeping a reverse-proxy path prefix) and append `token`. `/public/session/{id}/track/{n}` (some versions) is handled by the same code but UNVERIFIED.
- HLS segment URLs would not inherit the query token; we always send `forceDirectPlay: true` (VERIFIED-LIVE: plain file tracks come back).
- URLs from `PlaybackSession.tracks[].url` and `coverUrl` contain the token. Do not log or display them.

## Endpoints
| Call | Status | Shape used |
|---|---|---|
| `GET /ping` | VERIFIED-LIVE | `{"success":true}`, unauthenticated |
| `GET /api/libraries` | VERIFIED-LIVE | `{"libraries":[{id,name,mediaType("book"\|"podcast"),...}]}` |
| `GET /api/libraries/{id}/items?limit=0&minified=1&sort=media.metadata.title` (was minified=0 until 2026-12-24; the minified form still carries every field `parse::bookSummary` reads) | VERIFIED-LIVE | `{"results":[item],"total","limit","page","sortBy","sortDesc",...}`. All ~100 items came back in one ~165 KB response in ~10 ms, so no paging is implemented (limit=0 is not slow here). Item: `id, addedAt(ms), mediaType, media.duration, media.metadata.{title,authorName,narratorName,seriesName ("Name #N", several joined by ", "),description}`. No per-user progress, no chapters. |
| `GET /api/me` | VERIFIED-LIVE | user object with `mediaProgress[]` (`id, libraryItemId, episodeId(null for books), progress 0..1, currentTime, isFinished, duration`) and `bookmarks[]`. We key progress by libraryItemId, skip entries with an episodeId, and keep the progress `id` for deletion. `fetchItems` calls this first and merges progress into `BookSummary`. |
| `GET /api/items/{id}?expanded=1` | VERIFIED-LIVE | `media.chapters[{id,start,end,title}]` (dozens of chapters on a typical book), `media.tracks[{index,startOffset,duration,contentUrl,mimeType}]`, `media.audioFiles[...]`. The legacy `audioFiles`-only path is covered by a fixture only (UNVERIFIED live). |
| `POST /api/items/{id}/play` | VERIFIED-LIVE | body `{deviceInfo{deviceId,clientName,clientVersion}, forceDirectPlay:true, forceTranscode:false, mediaPlayer, supportedMimeTypes[...]}`. Response: `id, libraryItemId, displayTitle, displayAuthor, mediaMetadata.narratorName, chapters, duration, currentTime, startTime, audioTracks[...]`. `startSec = currentTime`. Creates a progress row for the book (currentTime 0) even if nothing is listened. |
| `POST /api/session/{id}/sync` | VERIFIED-LIVE | `{"currentTime","timeListened","duration"}`; `timeListened` is seconds since the previous sync. Reply plain `OK` (HTTP 200). |
| `POST /api/session/{id}/close` | VERIFIED-LIVE | same body; plain `OK`. |
| `GET /api/items/{id}/cover` | VERIFIED-LIVE | image bytes (`image/webp` with `width=`), `AbsClient::fetchCover` -> `coverFetched` |
| `POST /api/me/item/{id}/bookmark` | VERIFIED-LIVE | `{"time":12,"title":"..."}` -> `{libraryItemId,time,title,createdAt}` |
| `PATCH /api/me/item/{id}/bookmark` | VERIFIED-LIVE | same body; the bookmark is found by `time`; returns the bookmark. |
| `DELETE /api/me/item/{id}/bookmark/{time}` | VERIFIED-LIVE | plain `OK`. Time is a whole second (we floor it). |
| `DELETE /api/me/progress/{progressId}` | VERIFIED-LIVE | plain `OK`; `progressId` is the `mediaProgress[].id`, not the item id. `AbsClient::resetProgress(bookId)`. |
| `GET /api/me/listening-stats` | VERIFIED-LIVE (shape only) | `{totalTime, items{}, days{}, dayOfWeek{}, today, recentSessions[]}`. Not used by the client. |
| `GET /api/libraries/{id}/series?limit=N` | VERIFIED-LIVE (shape only) | `{results:[{id,name,nameIgnorePrefix,addedAt,books[]}],total}`. Not used: series grouping is derived from `seriesName` of the loaded items. |
| `GET /api/libraries/{id}/authors` | VERIFIED-LIVE (shape only) | `{authors:[{id,name,numBooks,imagePath,...}]}`. Not used, same reason. |
| `PATCH /api/me/progress/{itemId}` (audio) | VERIFIED-LIVE 2026-12-18 | `{currentTime, progress, duration}`; creates the row if missing; `progress` is not derived from `currentTime`, send it. Plain `OK`. |
| `POST /api/session/local` | VERIFIED-LIVE 2026-12-18 | offline session upload, see `docs/mobile/android-design.md` section 8; idempotent per `id`; `lastUpdate` afterwards is off by the server's UTC offset, so PATCH after it |
| `POST /api/session/{id}/sync` on a closed or unknown session | VERIFIED-LIVE 2026-12-18 | 404 `Not Found` |
| `POST /auth/refresh` | exists (401 `Invalid refresh token` for a bad token); success path UNVERIFIED | header `x-refresh-token`; refresh token from `/login` with `x-return-tokens: true`. Server 2.39.0 still accepts the legacy token. |
| `GET /socket.io/?EIO=4&transport=websocket` | VERIFIED-LIVE 2026-12-19 (2.39.0) | engine.io v4: `0{sid,pingInterval:25000,pingTimeout:20000}`, client `40`, server `40{sid}`, client `42["auth",<access token>]`, server `42["init",...]`. A session sync or close emits `42["user_item_progress_updated",{id,sessionId,deviceDescription,data:{...progress row...}}]` (`deviceDescription` is `"null null / null"` for a client that sent no device info); `PATCH /api/me/progress` emits `42["user_updated",{...user incl. token and the whole mediaProgress...}]` instead. See `docs/sync.md`. |
| `POST /login` | mock only (live uses an API key) | body `{"username","password"}`; 401 plain text on bad credentials |

Sync cadence is the player's job (SPEC: every 15 s while playing, plus pause/seek/close). `AbsClient` clamps negative values to 0 and does no scheduling.
Residue: a play session creates a `mediaProgress` row; delete it with `resetProgress` if a test must leave no trace.

## Class map (src/api)
- `AbsClient` (implements `IPlaybackBackend`): login, ping, fetchLibraries, fetchMe, fetchItems, fetchItemDetail, startSession/syncSession/closeSession, `coverUrl`. Extra signals: `sessionSynced`, `sessionClosed`, `requestFailed(op, error, authFailed)`.
- `Session`: login state, restore on start (validates via `/api/me`; only a 401/403 signs out, an unreachable server keeps the session with an error text). Exposes `client()`. Takes an `ITokenStore` (keychain by default; tests inject memory).
- `LibraryModel`: roles per SPEC plus properties `searchText, sortKey(Title|Author|Series|Added|Progress), sortDescending, filter(All|InProgress|NotStarted|Finished), count, totalCount`; `setBooks()`, `updateProgress()`, `indexOfBook()`. Search: each word must match title, author or series. Title sort ignores a leading The/A/An; series sort is numeric by `#N`.
- `ChapterModel`: roles `title startSec endSec index`; `indexAt(sec)`. Note for QML: the role `index` is shadowed by a delegate's built-in `index`; use `model.index`.
- `BookmarkModel(AbsClient*)`: roles `title timeSec createdAt`; property `bookId` (shows the client's cache, then refreshes), `count`; invokables `add(title,timeSec)` (empty title -> "Bookmark at h:mm:ss"), `rename(row,title)`, `remove(row)`, `reload()`, `timeAt(row)`. `AbsClient`: `fetchBookmarks`, `createBookmark`, `renameBookmark`, `deleteBookmark`, `bookmarksFor`; signal `bookmarksReady(bookId, list)` (sorted by time); failures `requestFailed("bookmarks", ...)`.
- `LibraryCatalog(AbsClient*, LibraryModel*)`: multi-library. Property `libraries` (`LibraryListModel`, roles `libraryId name mediaType`; podcast libraries are hidden), `currentLibraryId/Name/Index`, `loading`, `error`, `preferredLibraryId` (the app persists it); invokables `refresh()`, `selectLibrary(id)`, `selectIndex(row)`, `reloadItems()`; signal `itemsLoaded`. Switching clears the book list, then loads the new library's items; stale responses for a library already left are ignored.
- `LibraryModel` additions: `sortKeyName` (string from `sortKeys`: title author series added progress duration), `sortOrder` (`Qt.AscendingOrder`/`Qt.DescendingOrder`), new enum value `SortDuration`, `seriesGroups` / `authorGroups` (`GroupModel`, roles `name count bookIds coverUrl durationSec`; series books in volume order; multi-series/author strings split on ", "), and `seriesFilter` / `authorFilter` strings that narrow the view to one group.
- `CoverCache(AbsClient*, dir = default, parent)`: disk cache in `$ABP_DATA_DIR/cache/covers` or `<CacheLocation>/covers`, one subfolder per server, 200 MB default cap (`maxBytes`), least recently used files removed first. `url(bookId,width)` returns the cached `file://` URL or, while downloading, the remote tokenised URL; `cachedUrl`, `request`, `clear`, `totalBytes`; signal `coverReady(bookId,width,fileUrl)`. The download uses the Authorization header, not the URL token. Ids with characters outside `[A-Za-z0-9_-]` are refused (path safety).
- `AbsClient` additions: `resetProgress(bookId)` -> `progressReset`, `fetchCover(bookId,width)` -> `coverFetched`. `BookProgress.id` and `abp::Bookmark` live in `abs_parse.h`.
- Not registered with the QML engine here (no qml module in this lane); the build lane / main.cpp should `qmlRegisterType`/`setContextProperty` them. Q_PROPERTY/enums are ready for it.

## Fixtures
`library-items.json` (synthetic public-domain library, 67 books, same shape as a real reply), `library-items-2.json` + `libraries-multi.json` (second library), `bookmark.json` (live bookmark shape), `login-ok.json`, `me.json` (progress for two fixture book ids), `libraries.json`, `ping.json`, `item-expanded.json` + `item-expanded-legacy.json` (3 files, 3 chapters), `play-session.json`. The token inside is the dummy `FIXTURE.token.not-a-real-secret`.
