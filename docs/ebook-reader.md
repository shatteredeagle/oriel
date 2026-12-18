# Ebook reader (Read Along)

Oriel can show the EPUB that belongs to the audiobook you are playing and keep it in step with the narration. It needs a
BookBridge server (the KOSync-compatible "device sync" side), because the audio-to-text alignment
(the "word map") is built there. Without a server configured the feature is invisible.

Everything is native: EPUB parsing, layout with `QTextDocument`, painting with `QPainter`. There is no web view, no web
engine and no new third-party library.

## Setup

Settings, "Ebook sync server (BookBridge)":

| Field | Example |
|---|---|
| Server address | `http://tower.lan.example.com:5758/koreader` |
| User name | the KOSync user |
| Password | stored in the OS keychain (QtKeychain, service `oriel`, account `bookbridge:<user>`), never in a settings file |

The address and user name are in the normal settings store. "Test Connection" fetches the manifest. The password is only
ever used as its MD5 hex digest in the `x-auth-key` header (the KOSync scheme), together with `x-auth-user`. Nothing is
logged.

When an audiobook is loaded, Oriel asks the server whether it has an EPUB for that item (the `abs_id` in the manifest is
the Audiobookshelf library item id) and fetches the word map. When the map is ready, Now Playing shows **Read Along**.

## Using it

- **Follow mode** (default): the page turns when the narrator reaches the next page, and the sentence being read is
  highlighted. Seeking in the player moves the reader too.
- Turn pages with a click or tap (left 30% goes back, the rest goes forward), a swipe, the mouse wheel, Left/Right or
  PageUp/PageDown. Doing so pauses follow mode; the footer then shows **Jump to audio**. Landing on the page the audio is on
  resumes follow mode by itself.
- **Play from here** seeks the audiobook to the first word on the current page. It goes through the normal player, so the
  position reaches Audiobookshelf through the usual progress sync. The reader never writes progress itself.
- **Contents** lists the book's table of contents. **Aa** sets text size (also `Ctrl+=` / `Ctrl+-`), serif or sans,
  Auto / Light / Sepia / Dark, and the sentence highlight (also in Settings).
- Closing the reader (leaving the page) tells BookBridge to propagate the position (`POST .../sync-now`).

Chapters that the word map does not cover fall back to matching chapter titles between the EPUB and the audiobook, which
only moves the reader to the start of the right chapter.

## Ebooks without audio

An Audiobookshelf library can hold ebooks next to audiobooks (a book library whose folder has `.epub` files). An item that has an ebook and no audio files is an ebook item:

- It shows in the library with "Ebook" where the duration would be, and its progress bar is how much you have read.
- A double click (or Read in the context menu) opens it in the reader. Nothing is played, no BookBridge server is needed, and the Read Along button stays hidden.
- The file comes from `GET /api/items/{id}/ebook`. The saved position comes first from `GET /api/me/progress/{id}`, so another device's position wins over what was cached at sign-in.
- The position goes back with `PATCH /api/me/progress/{id}` as `ebookLocation` (an EPUB CFI) and `ebookProgress` (0..1): 2.5 seconds after you stop turning pages, and when the reader closes. Reaching the last page of the last chapter sets the item finished; the flag is never cleared by the reader, so an audiobook that also has an ebook keeps its audio state.
- The CFI is `epubcfi(/6/<2*(spine index+1)>!<path>)`, the same step list the word map uses, so other clients can read it. When reading another client's CFI, id assertions are ignored, ranges use their start, and a path that names an element lands on the first text inside it.
- Progress for the whole book is estimated from the uncompressed size of the chapters, not from page counts (which depend on the window).
- Only EPUB opens. PDF and other formats show a message.

## Audiobooks that also have an ebook

When Audiobookshelf holds an ebook next to the audio, the item can be read without BookBridge and without a word map:

- **Read** in the book context menu (library grid and list), and **Read** in the metadata column of Now Playing for the loaded book. Both call `openEbookItem`, the same path as ebook-only items.
- Plain mode never follows the audio: `onAudioPosition` is ignored without a word map, so the narrator cannot move the page, and no sentence is highlighted. Playback is not stopped or paused.
- Only `ebookLocation` and `ebookProgress` are written. `saveEbookProgress` leaves `isFinished` alone except when the last page is reached, and never touches `currentTime`, so audio progress is not affected.
- **Read Along** (word map, BookBridge) is a separate entry. Opening the plain reader for the book that is playing drops the Read Along state; closing the reader probes the book again, so the Read Along button returns once the map is ready. Another book starting while the plain reader is open closes it, as before.

## Listen to any ebook (text to speech)

A plain ebook (an ebook item without audio) can be read aloud with the system speech engine. The **Listen** button in the reader toolbar is hidden in Read Along mode (the narrator is the audiobook) and in builds without a speech engine.

- **Start.** Listen opens a small popup; **Read from this page** speaks from the top of the current page, sentence by sentence (`SentenceIndex`, the same splitter as Read Along). A sentence that began on the previous page is spoken from where the page starts. The sentence being spoken gets the normal sentence highlight (the "Highlight the sentence being read" option applies; with it off the book is still read).
- **Pages and chapters.** When the next sentence starts on the next page the page turns by itself; at the end of a chapter speech continues into the next one, until the end of the book. The usual debounced position save (`saveEbookProgress`) follows the page, so the position on the server advances while you listen.
- **Controls.** Pause / Resume in the popup, and **Space** once speech has started (Space then belongs to the reader instead of the player's play/pause). Stop ends it and clears the highlight. Speed, voice and "Stop at the end of the chapter" are in the popup and remembered (`reader/tts/*` in the settings store). Speed applies from the next sentence.
- **Manual page turns stop it.** Turning a page, jumping in Contents, closing the reader or opening another book stops speech cleanly and keeps the page the user asked for. Resizing the window does not.
- **Code.** `TtsEngine` (`tts_engine.h`) is the speech back end interface: one utterance at a time, asynchronous (`finished` signal), never blocking the GUI thread. `SystemTtsEngine` wraps Qt TextToSpeech; `TtsReader` (`tts_reader.cpp`) holds the logic and talks to `ReaderController` through a small block (`speakAt`, `clearSpoken`, `advanceChapterForSpeech`, the `userNavigated` signal). Tests use `FakeTtsEngine` (`tests/reader/fake_tts.h`).
- **Optional dependency.** CMake option `ABP_TTS` = `AUTO` (default: use Qt6 TextToSpeech if it is installed), `ON` (require it) or `OFF`. Without the module the engine compiles out, `reader.tts.available` is false and the button never shows. Packaging: macdeployqt bundles the module and its plugin (build-dmg.sh checks), the AppImage script adds the `texttospeech` plugin when the binary links it.
- **Limits.** The voice list is the engine's list for the current locale; the book's language is not detected. Engines without a native pause (decided at run time from `engineCapabilities`) stop and say the current sentence again on Resume. Voice quality and available voices are the operating system's (speechd/flite on Linux, AVFoundation on macOS, SAPI/WinRT on Windows; only Linux has been run).

## Offline ebooks

- The EPUB downloads like an audiobook, through the same manager, under the key `ebook:<itemId>` (`ebookKey()` in `download_source.h`). It sits next to the item's audio download, so an audiobook with an ebook can have either, both or neither. The file is `books/<key hash>/track-000-1.epub` in the downloads folder, size-checked against the size the server reports, with resume, cancel and remove like audio. Source: `GET /api/items/{id}/ebook` (plan from `GET /api/items/{id}?expanded=1`, `media.ebookFile`). Only EPUB is downloaded.
- Context menu: ebook-only items use the normal Download / Cancel / Remove Download entries; an audiobook with an ebook gets Download Ebook / Cancel Ebook Download / Remove Ebook Download in addition. The Downloads page lists ebook downloads with an ebook mark and opens them in the reader.
- `ebookRequested` is answered from the downloaded file when there is one (`DownloadManager::ebookPath`), otherwise from the server. With a local file the app asks the server only for the saved position (`fetchEbookPosition`, 4 s timeout); if it does not answer, the local position is used.
- **Positions.** `ebook-positions.json` in the downloads folder (`EbookPendingStore`) keeps the last position of each ebook that was read: item id, CFI, fraction, the device clock when it was saved, and a *dirty* flag. Every position is written there first and then sent. It stays dirty until Audiobookshelf accepts it. Unsent positions are retried when you sign in and once a minute with `syncEbookProgress`, which first reads the server's progress: if the server's `lastUpdate` is later than our save time and its location differs, the upload is skipped and the server's position replaces ours locally. Otherwise it is uploaded. Where to open: server unreachable, local position; local position not dirty, server's; dirty, local unless the server's is newer. Delivered entries are kept for 90 days (so an offline restart still resumes), unsent ones indefinitely.
- Limit: `lastUpdate` is the server clock and the save time is the device clock; a skewed clock or audio progress written by another device after you stopped can make a position count as superseded when it was not. The cost is a lost offline position, never an overwritten newer one.

## Library

A switch in the toolbar (All / Audiobooks / Ebooks) appears when the loaded library has both kinds (`LibraryModel::hasBothKinds`). Ebooks lists every item that has an ebook, including audiobooks with one; Audiobooks lists items with audio. Grid covers of items that have an ebook carry a small book badge (`hasEbook` role).

## The word map, as verified

`GET <base>/device-sync/books/<abs_id>/word-map` (200 ready, 202 still building, 409 no ebook, `ETag`/`If-None-Match`
supported). Checked against a real 12.7 hour book (107 237 points, `align_method: ctc`):

```
{ abs_id, map_version, duration, status, format, quality_score, epub:{filename,sha256},
  chapters:[{href, spine_index, spine_step}],
  points:[[audio_seconds, chapter_index, "/4/2/4/1:17"], ...] }
```

- Field 2 of a point is an index **into `chapters`** (not a spine index and not a spine step). `chapters[i].href` is the zip
  entry name of the XHTML document (`OEBPS/....htm`).
- The path is a step list starting at `<html>`. An even step `2n` is the n-th **element** child (1-based). An odd step
  `2k+1` is the text between element k and element k+1 (k = 0: the text before the first child element), with comments
  not splitting text. `:17` is a character offset into that text node's raw text (entities decoded, whitespace
  untouched). It marks where a word or short phrase **starts**.
- Points are sorted by time, and in document order inside a chapter. All 107 237 points of the test book resolve to a
  position in the laid-out document, none go backwards, none land on whitespace.
- Spot check: the point at 20 603.857 s is `/4/172/1:100` in chapter 20, where the text reads "... Maybe |Prof did have a
  point, though ..." (the offset sits on the first letter of a word).

`WordMap::parse` skips malformed points and any that would run backwards in time or chapter, and rejects a map whose
`status` is not `ready`. Disk cache: the body and ETag are kept per book; the server answers 304 while the map is current,
so the cached copy always matches `map_version`.

## How it fits together (`src/reader`, target `abp_reader`)

| Piece | Job |
|---|---|
| `inflate`, `zip_reader` | Zip access without private Qt API (stored and deflate, CRC checked, size capped). |
| `dom`, `css`, `epub_book` | Lenient XHTML parsing, a tiny CSS subset, container.xml, OPF spine, nav/NCX table of contents. |
| `chapter_document` | Builds one `QTextDocument` per spine item with `QTextCursor` and records where every DOM character landed, so a word-map path becomes a document position. Document positions equal offsets in the plain text. |
| `paginator` | Page size to page starts; (position <-> page) by binary search. Lines never straddle pages. |
| `sentence_index` | Sentence boundaries per chapter (abbreviations, initials, ellipses, dialogue tags); lookup by binary search. |
| `word_map`, `alignment` | Parsing and the audio seconds <-> (chapter, offset) tables, built lazily per chapter. Offsets do not depend on font or page size, so tables survive re-layout. |
| `bookbridge_client` | Manifest, EPUB download (cached by content hash), word map with 202 retry and backoff, sync-now. |
| `reader_controller`, `reader_image_provider` | Everything the QML needs; the page is rendered to a `QImage` served as `image://reader/page/<revision>`. |

Cost per player tick: one binary search over a chapter's points plus one over its sentences; about 1.6 microseconds in the
real-book check. The page image is re-rendered only when the page, the highlighted sentence, the theme or the layout
changes.

## Tests

- `tests/reader`: zip and deflate against Qt's zlib output, EPUB parsing, DOM-to-document offsets, pagination, sentence
  splitting on dialogue-heavy text, word-map parsing and edge cases, alignment, the client against a local mock server (202
  retry, 409, 304, auth headers), and the controller (follow, manual turns, play from here, highlight, themes).
  Fixture book: `fixtures/tiny.epub` and `fixtures/tiny-wordmap.json`, generated with original text by
  `fixtures/make_epub.py`.
- `tests/api` (`tst_pending`, `tst_extras`), `tests/downloads`, `tests/e2e` (`offlineEbookReading`): positions on disk, the newer-position rule, ebook download and local open with the server down.
- `mockups/tests/tst_ui.qml`: the reader button only with a word map, follow pause and jump, play from here, settings form.
- Optional, never in CI: `ABP_EPUB_FILE=book.epub ABP_WORDMAP_FILE=map.json ctest -R reader_real -V` checks a real book
  against its real map (every point resolves and is monotonic; the sentence never steps backwards when the audio is walked
  in 250 ms ticks; timing) and prints the sentence at several timestamps. No book is stored in the repository.

## Limits

- Highlight accuracy was checked by offsets and by reading the sentence text at sampled times, **not by listening**. The map
  quality is whatever BookBridge's aligner produced (`quality_score`).
- The word map and the EPUB are parsed on the GUI thread (a few hundred ms for a long book).
- Basic CSS only; tables are flattened; no footnote popups, no text selection, no search, no bookmarks in the reader.
- Offline ebooks and the offline position queue are tested against mock servers and a local file only; no real device or real server outage was tried.
- Cover and illustration pages render as images; very large images are scaled to the page.
- If BookBridge's EPUB differs from the one the word map was built for (`epub.sha256`), positions drift; the reader shows a
  warning in its footer in that case but still opens the book.
