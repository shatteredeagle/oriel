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

## Continue between listening and reading

For a title with both an audiobook and an ebook, **Read** opens at the place where you stopped listening (and **Listen**
starts where you stopped reading) when that was the most recent of the two, using the same word map. The reader opens there
without saving it as a reading position until you turn a page, and a snackbar offers Undo. How "most recent" is decided,
the 20 s / 2000 character tolerance for gaps in the map, and the setting that turns it off: `docs/sync.md`, "Listening and reading".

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
- **Read Along** (word map, BookBridge) is a separate entry. Opening the plain reader for the book that is playing drops the Read Along state; closing the reader probes the book again, so the Read Along button returns once the map is ready. Another book starting while the plain reader is open leaves it open (since R2-11).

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

One entry per title. ABS usually keeps the audiobook and the ebook as two items, often in two libraries ("Audiobooks" and "Ebooks"). The catalog (`LibraryCatalog`) loads every book library by default (the "All libraries" entry of the sidebar switcher, shown when there are two or more; picking one library scopes the list to it and is remembered) and `mergeEditions` (`src/api/book_merge.*`) folds each ebook-only item into the audio item of the same title:

- Match: normalized title (lowercase, accents and punctuation dropped, leading article and "(Unabridged)" removed) and primary author (first name of the author field). If no exact match is found, titles are compared again without their subtitle (text after `:` or ` - `). Items without an author never merge. Several editions: the smallest item id pairs first, so the result does not depend on load order; a spare edition stays its own row.
- The audio item stays the entry (`bookId`). It gains `ebookItemId` (the companion's id, or its own id when one item holds both), `ebookFormat`, `ebookProgress` and `ebookLocation`. Unmatched items stay as they are.
- Everything on the ebook side uses `ebookItemId`: the reader (`AppWindow.readBook` resolves it with `LibraryModel::ebookItemIdOf`), the ebook download key (`ebook:<ebookItemId>`), `fetchEbook`, and the progress PATCH, which goes to the ebook item. Audio, Read Along and audio downloads keep using `bookId`.
- Covers and rows show format glyphs: headphones, book, or both. The context menu offers Listen, Read and Read Along; an entry with one format shows only that one. A merged entry's status reads "Listened 40% · Read 12%".
- To list only one format, type `format:ebook` or `format:audio` into the search box (it combines with other words).

See [Reader layout modes and keyboard](reader-modes.md) for the two-page and scroll layouts, the page-turn animation and all reader keys.

## Search, selection, links, bookmarks and highlights

These work for every book the reader opens (ebook-only items and audio-follow mode alike).

**Search.** `Ctrl+F` (or Search in the toolbar) opens a field under the toolbar. Typing searches after a short pause, Enter goes to the next match, Shift+Enter to the previous one, `F3` / `Shift+F3` also work, and List shows every match as chapter plus snippet. A click jumps to the match, and the matches on the page are painted (the current one stronger). The search is case-insensitive, needs two characters, covers all linear spine items and stops at 1000 matches. It runs in slices of about 10 ms on the GUI thread (`BookSearch`, `src/reader/book_search.*`) so a large book never blocks the window; hits are offsets in the chapter's plain text, which do not change with font or window size. Escape or Close clears the marks.

**Selection.** The page is an image, so the pointer is mapped to a document position through the text layout (`QAbstractTextDocumentLayout::hitTest`). A mouse drag selects, double click takes the word, triple click the sentence (`SentenceIndex`), a touch long press the word; a touch swipe still turns the page. The selection is painted on the page, is limited to the current page and is dropped when the page changes. `Ctrl+C` or Copy puts the text on the clipboard. Because a double click must not also turn the page, a plain click on the page waits 220 ms before turning (keys, wheel and swipes are immediate).

**Links.** `ChapterDocument` records every `<a href>` (range and href). A tap on a link: an `http(s)` address asks "Open this link in your web browser?" and only opens on Open (`ReaderController::openExternal` accepts nothing but http and https); `mailto:` and other schemes are ignored. A link into the book resolves against the spine. If it names a fragment whose block is a short (up to 600 characters) non-heading paragraph, such as a footnote, the text shows in a popup with Go to note; anything else jumps. A jump keeps a history of up to 50 places, Back in the toolbar or `Alt+Left` returns to the page you left. The history holds chapter and text offsets, never page numbers.

**Bookmarks and highlights.** Audiobookshelf has no ebook bookmark API, so both are local: `<app data>/reader/annotations.json` (`AnnotationStore`), keyed by library item id:

```
{"version":1,"books":{"<itemId>":{"bookmarks":[{"id","cfi","spine","off","chapter","snippet","created"}],
  "highlights":[{"id","cfi","endCfi","spine","off","end","chapter","text","note","created"}]}}}
```

Positions are EPUB CFIs made with `cfi::make(spine, ChapterDocument::pathAt(offset))` and read back with `docOffsetNear`; `off`/`end` (plain-text offsets, independent of layout) are a fallback and the sort key. The end of a highlight is the CFI of its last character. A page is bookmarked when a bookmark falls inside it, so changing font size or window size keeps the mark on whichever page now holds that text. Bookmark button or `Ctrl+B` toggles; Contents has Chapters, Bookmarks and Highlights tabs. Selecting text offers Copy, Highlight and Add note; tapping a highlight opens its note for editing or removal. Nothing is sent to the server.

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

### Gaps and the drift guard

A real map has stretches with no points at all (45 to 223 s in the 12.7 h test book; one hour of it has eight): the audio
there is not 1:1 with the text (narrator's notes, music, text the map could not align). `Alignment::inGap(sec)` reports
a gap when the previous point is more than `kGapSeconds` (20 s) behind and a later point exists. Before the first point
and after the last one there is no gap (the end is `AfterEnd`, after 5 s).

- **Hold.** In follow mode, inside a gap the reader keeps the last position: no page turn, no highlight advance, no
  extrapolation, never backwards. `ReaderController.audioInGap` is true while that holds (and only in follow mode with a
  map), so the UI can say so. "Jump to audio" in a gap goes to the held position.
- **Drift guard.** The first point after a gap is checked against the held position. Forward of it (any distance, also
  into another chapter) is taken at once, as one page change (one chapter change when it crosses chapters). Behind it by
  more than `kBackToleranceChars` (200 characters, or an earlier chapter) it is held back until a second, different point
  agrees with it (within the same tolerance); a single bad point cannot pull the reader backwards. Outside this
  situation (no gap just ended) nothing is guarded: a seek back inside the flow follows at once.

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

## On phones and tablets (Android, `qml/mobile/ReaderPage.qml`)

The page is the same `ReaderStage` as on the desktop, in a full-screen page that hides the tabs and the MiniPlayer. The
chrome is drawn over the page and hides itself; tap the centre to bring it back. Left third of the page goes back, right
third forward (no delay: there is no double tap), a swipe turns the page too. Long press selects a word, drag on to
grow it; the bar has Copy, Sentence, Highlight and Note. The Aa sheet holds size, typeface, theme (Auto, Light, Sepia,
Dark), line spacing, margins and the tap-anywhere-forward option. Contents, bookmarks and highlights are one sheet with
three tabs; search results, footnotes, the external-link question and the note editor are sheets as well.

- Read Along (an audiobook that has a word map): the bottom bar has play/pause and skip back and forward for the audio, "Jump to audio" when you have read ahead and "Play from here"; the one-line footer shows "Audio not in text here" when the audio is in a map gap.
- Listen (an ebook with no audio): the headphones button opens a sheet with start, pause, stop, speed, voice and "stop at the end of the chapter".
- The screen stays on while Read Along follows playing audio or Listen speaks (Settings, Reader, "Keep screen on"), through `platform.setKeepScreenOn`.
- `ReaderController` gained `lineHeight` (percent, saved as `reader/lineHeight`) and `pageText` (the plain text of the page on show, which the phone page gives to TalkBack).
- Tests: `mockups/tests/tst_mobile_reader.qml` (chrome, tap zones, selection bar, every sheet, Read Along, keep screen on, rotation, the Settings rows) against the mock reader; `tst_controller` covers `lineHeight` and `pageText`. Renders: `mockups/mobile/mobile-reader-*.png` from `mockups/render/scenes/a6-reader.json`.

## Tests

- `tests/reader`: zip and deflate against Qt's zlib output, EPUB parsing, DOM-to-document offsets, pagination, sentence
  splitting on dialogue-heavy text, word-map parsing and edge cases, alignment, the client against a local mock server (202
  retry, 409, 304, auth headers), and the controller (follow, manual turns, play from here, highlight, themes).
  `tst_gap.cpp` builds a map with two gaps from the fixture and tests detection boundaries, hold, jump after a gap,
  outlier rejection and the `audioInGap` signals.
  Fixture book: `fixtures/tiny.epub` and `fixtures/tiny-wordmap.json`, generated with original text by
  `fixtures/make_epub.py`.
- `tests/api` (`tst_pending`, `tst_extras`), `tests/downloads`, `tests/e2e` (`offlineEbookReading`): positions on disk, the newer-position rule, ebook download and local open with the server down.
- `mockups/tests/tst_ui.qml`: the reader button only with a word map, follow pause and jump, play from here, settings form.
- `tests/reader/tst_features.cpp` (fixture `fixtures/links.epub`, made by `fixtures/make_links_epub.py`): search (case, short queries, 1 ms slices keep the event loop alive, next/prev/wrap, survives re-layout, painted), selection by drag/word/sentence and copy, link recording, internal jumps and Back, same-file links, footnote popup, external links asking first, bookmarks and highlights surviving font and window changes and a restart, the JSON file format.
- `mockups/tests/tst_ui.qml`: the reader button only with a word map, follow pause and jump, play from here, settings form, and (mock reader) the search bar, selection and copy bar, mouse drag, link/footnote/external popups with Back, bookmark and highlight lists.
- Optional, never in CI: `ABP_EPUB_FILE=book.epub ABP_WORDMAP_FILE=map.json ctest -R reader_real -V` checks a real book
  against its real map (every point resolves and is monotonic; the sentence never steps backwards when the audio is walked
  in 250 ms ticks; timing) and prints the sentence at several timestamps. No book is stored in the repository.

## Limits

- Gaps: the hold is by time (20 s), not by content; a map gap shorter than that still freezes the highlight on the last
  point as before. After a gap, a seek far back is believed only once a second point agrees, so with the audio paused the
  reader waits until it plays on. Not tried with real audio, only with a gappy map built in `tests/reader/tst_gap.cpp`.

- Highlight accuracy was checked by offsets and by reading the sentence text at sampled times, **not by listening**. The map
  quality is whatever BookBridge's aligner produced (`quality_score`).
- The word map and the EPUB are parsed on the GUI thread (a few hundred ms for a long book).
- Basic CSS only; tables are flattened; no footnote popups, no text selection, no search, no bookmarks in the reader.
- Offline ebooks and the offline position queue are tested against mock servers and a local file only; no real device or real server outage was tried.
- Basic CSS only; tables are flattened. Selection cannot span pages; highlights and bookmarks stay on this device (no sync); search is literal text (no regular expressions, no whole-word option); a footnote that spans several paragraphs shows only the first one.
- Cover and illustration pages render as images; very large images are scaled to the page.
- If BookBridge's EPUB differs from the one the word map was built for (`epub.sha256`), positions drift; the reader shows a
  warning in its footer in that case but still opens the book.
