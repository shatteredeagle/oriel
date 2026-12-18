# Browse snapshot (`browse.json`)

Written by the headless core (`OrielCore`, writer only), read by the Java `LibraryCallback` before Qt has booted. It is the whole Android Auto browse tree in one small file, so the car gets its first answer in tens of milliseconds, offline, with the core still starting (design section 16.3). Code: `src/api/browse_snapshot.{h,cpp}`; the core writes it to `<data dir>/browse.json` (`OrielCore::snapshotPath()`); tests: `tests/api/tst_catalog.cpp`, `tests/app/tst_core.cpp`.

## Format (version 1)

One compact JSON object. Object keys are sorted (Qt's `QJsonObject` order), arrays are in tree order, numbers are integers except `generatedAt`. The same catalog, download set and `generatedAt` always give the same bytes, whatever order the input came in.

```json
{
  "version": 1,
  "generatedAt": 1700000000000,
  "nodes": {
    "root":          {"title": "Oriel", "items": [ ...four tabs... ]},
    "tab:continue":  {"title": "Continue Listening", "items": [ ...books... ]},
    "series:Saga":   {"title": "Saga", "items": [ ...books... ]}
  }
}
```

`nodes` maps a parent media id to its children. `root` is the entry point. Java answers `onGetChildren(parentId)` with `nodes[parentId].items`, and `onGetLibraryRoot` with the four items of `root`. An id with no node is an error result, not an empty list. A missing file (first run, signed out) is an error result with a message (design 16.7).

Item fields:

| Field | Type | Meaning |
|---|---|---|
| `id` | string | Opaque media id. `book:<itemId>` is playable, everything else is a folder. Folder ids carry the percent-encoded name (`series:Foo%20Bar`) |
| `title` | string | Display title |
| `sub` | string, optional | Subtitle: the author of a book |
| `browsable` | bool | `true` for a folder or tab |
| `count` | int | Folders only: number of children |
| `dur` | int | Books only: duration in seconds |
| `state` | int | Books only: completion, 0 not played, 1 partially played, 2 fully played (maps to `COMPLETION_STATUS_*`) |
| `pct` | int | Books only: progress in per mille, 0 to 1000 (divide by 1000 for `EXTRA_COMPLETION_PERCENTAGE`) |
| `dl` | bool | Books only: downloaded (maps to `STATUS_DOWNLOADED` / `STATUS_NOT_DOWNLOADED`) |

There are no cover urls and no tokens in the file. Artwork is resolved by Java from the item id (`CoverProvider`).

## Tree

| Parent id | Children | Order | Cap |
|---|---|---|---|
| `root` | `tab:continue`, `tab:recent`, `tab:library`, `tab:downloads` (never more than four) | fixed | 4 |
| `tab:continue` | started, unfinished audiobooks | last listened first (server `lastUpdate`), then title | 20 |
| `tab:recent` | audiobooks | `addedAt` newest first | 30 |
| `tab:library` | `list:series`, `list:authors` | fixed | 2 |
| `list:series`, `list:authors` | `series:<name>` / `author:<name>` folders, or `bucket:series:<n>` / `bucket:author:<n>` when there are more than 100 | name, case and diacritic insensitive | 100 per level |
| `bucket:series:<n>` | folders of that bucket (bucket title is the letter range, e.g. `A-F`) | name | 100 |
| `series:<name>` | its books | volume number, then title | 100 |
| `author:<name>` | the author's books | title (leading "The", "A", "An" ignored) | 100 |
| `tab:downloads` | audiobooks with a finished download | title | 500 (safety cap; the design says all) |

Ebook-only entries are never in the tree (audiobook only in the car). A multi-series or multi-author book appears under each of its series and authors. The offline root hint (`EXTRA_OFFLINE`) is handled in Java by returning only `tab:downloads`.

## When it is written

`OrielCore` (only when `CoreOptions::browseSnapshot` is on, and only in the single writer) rewrites the file, atomically (`QSaveFile`), after a catalog load completes, after the persisted catalog is restored at start, after a download starts or finishes, on a shutdown, and when item progress changes. Changes are debounced by 2 s. A rewrite that only moves progress numbers (same tree, same `state` and `dl` flags; `snapshotStructureKey` equal) waits at least 60 s, so playback does not rewrite the file every tick. A core with an empty library never replaces an existing snapshot (signed out, or before the first load).

## Reading it

`snapshotFromJson` is the C++ reader used by the round-trip tests. The Java reader needs only `org.json`: read the file once, keep the `nodes` object, look up by parent id. Reject any `version` other than 1. Because the writer renames a finished temp file into place, a reader never sees a half-written file.
