# Reader layout modes and keyboard

The desktop ebook reader (`qml/views/ReaderView.qml`) can show a book in three layouts and answers to the keyboard. The phone's reader (`qml/mobile/ReaderPage.qml`) is unchanged: it always shows one page, because the controller only offers the other layouts to a host that asks (`modesEnabled`, set by `ReaderView`).

## Layout modes

Chosen in the reader's display options (the **Aa** button, section **Layout**). The choice is a reader setting like the font and theme (`reader/layoutMode` in the settings store), so it is kept between books and sessions. The default is **Page**, which is how the reader always worked.

| Mode | What you see | Notes |
| --- | --- | --- |
| Page | One page image, as before. | Clicks and the wheel turn pages. |
| Two pages | Two pages side by side. | Needs room: the reading area must be at least 860 px wide (the sidebar counts, so about a 1130 px window). Narrower, it shows one page and the options say so; wider again, it returns by itself. |
| Scroll | The chapter as one column you scroll. | Wheel, trackpad, a scroll bar on the right, keys. |

### Two pages

`ReaderController` lays the chapter out for one column (`(width - 48) / 2`) and `renderPage()` draws page `n` on the left and `n + 1` on the right into one image, with a 48 px gutter. Pairs are always (0, 1), (2, 3), ... inside a chapter, so the pairing is stable: a chapter starts on the left page of its first pair, `nextPage` and `prevPage` move by two, and going back from the start of a chapter lands on the last pair of the previous one. A chapter with an odd number of pages ends with one page and a quiet empty right side: three faint dots mark the end of the chapter there (nothing can be selected on it). The display options have **Start chapters on a right page** (setting `reader/startChaptersOnRight`, off by default): a chapter then opens like a book's recto, the left page of its first pair blank, and the pairs become (blank, 0), (1, 2), (3, 4), ... The pairing is still fixed within a chapter (`pairBase()`), so `nextPage`, `prevPage` and going back from a chapter start behave as before, and the first pair is the one `page()` reports as 0. Selection, links, highlights, search marks and the selection bar work in both columns (`hitTest` and `charRect` know which column a point or character is in). A click on the left page goes back, on the right page forward.

### Scroll

Scroll mode does not render a tall image and does not use a `Flickable`. The controller keeps a scroll offset (`m_scrollY`, in document pixels) into the same laid-out chapter, and `renderPage()` draws the window of that size at the offset. The QML side is the same `Image`; each scroll step asks for a new window (`revision` changes), and a window is cheap to draw, so a chapter of any length costs the same. The reasons for this over tiles in a `Flickable`:

- Every feature already speaks "position in the chapter", so none of them needs a second code path. Selection, highlights, search marks, the sentence being read, links and taps all work on the window with the same code as on a page. The hit-test, rectangle and paint functions take their origin from "the view" (page band or scroll offset).
- Nothing is cached per tile, so there is nothing to invalidate on a resize, a font change or a theme change.
- The cost is that scrolling is driven by input events (`WheelHandler`, the keys, the scroll bar) instead of a flick with momentum. A trackpad's own kinetic events are passed through; a plain wheel moves about three lines a notch.

The view is described by `viewStart()` and `viewEnd()`, the document positions of the first and last visible characters (for a page, its range; for a spread, both pages; for scroll, found by hit-testing the top and bottom of the window). Everything that used "the first character of the page" now uses `viewStart()`:

- **Saved location (CFI)** and **progress**: the CFI is taken from `viewStart()` (the first visible character), so a scroll position is saved and restored like a page. Reopening in any mode lands on the line that was at the top. The debounced save timer restarts on every scroll step.
- **Resize / font change / mode switch**: the reader keeps the first visible character and lays out again, so the text stays where it was (within a line or two when the mode changes).
- **Bookmarks**: "this page is bookmarked" means a bookmark lies inside the window; the toolbar bookmark button toggles the bookmark at the first visible character. Jumping to a bookmark scrolls to it.
- **Search**: next and previous match scroll only when the match is not already fully on screen; otherwise the highlight just changes colour. A match that is off screen is placed a fifth of the way down the window.
- **Follow the audio, text to speech**: the reader scrolls only when the sentence being read leaves the window, and then puts it a fifth of the way down, so the text holds still while you read it.
- **Selection and highlights**: a selection is kept when you scroll. While you drag a selection and hold the pointer past the top or bottom edge (or within 12 px of it), the chapter scrolls toward it, faster the further out the pointer is, and the selection follows (`autoScrollSelection()`, driven by a 30 ms timer in `ReaderStage`). When the selection is partly or wholly out of sight the Copy, Highlight and Note bar stays: it uses the visible part of the selection, or a thin rectangle on the nearest edge (top when the selection is above, bottom when below), and the view clamps the bar inside the page.
- **Page numbers**: "Page x of y" shows the page that holds the first visible character.
- **Chapter boundaries**: the wheel never leaves the chapter by itself, but a few more notches past the end (or start) carry on into the next (previous) chapter, as does the next-page key at the bottom.

### Page-turn animation

Section **Page turn** of the same popover: None (default), Slide or Fade. It applies to the page and two-page layouts (the choice is hidden while scrolling) and lasts 180 ms. Slide: the old page slides out to the side it leaves on while the new one slides in from the other (up to a quarter of the width, 160 px at most), both fading. Fade: the old page cross-fades into the new one. The old page comes from the image provider (`image://reader/prev/<n>` keeps the page image before the last one requested). A turn that arrives while an animation runs (a key held down) cancels it at once and just shows the page.

**Reduce motion**: Settings > Accessibility has a **Reduce motion** check box (`prefs.reduceMotion`, kept in the `ui` settings group). `AppWindow` binds it to `Theme.reduceMotion`, and the app's own animations take their duration from `Theme.ms(n)`, which is 0 then: the reader's page turns, the scrubber's easing, the reader's fade of the chapter overlay. The display options say so when it is on. The choice of Slide or Fade is kept, it just does not play. Not covered: the animations built into Qt Quick Controls (popup and menu transitions) and the phone's sheets, which still use their own fixed durations.

## Performance

Resizing the window or rotating a phone lays the chapter out again. What keeps that cheap (see `tests/reader/tst_perf.cpp`, a 90 000-word chapter of about 500 pages on a 390 px wide phone; before and after on the development machine, release build):

- **Laid-out chapters are cached** by `(spine, font family, size, line height, column width, height, rtl)` (the last three, in `ReaderController::m_laid`). A chapter that is replaced on show, by a chapter move or by a relayout, keeps its document and its pagination under its key, so rotating back, stepping to the previous chapter and back, or switching between Page and Scroll at the same size shows the pages again without parsing or laying out anything. Rotate back: about 370 ms before, about 60 ms now. Documents built only for positions (search, the audio alignment) are found in the cache too.
- **The resize is debounced** and adaptive: the relayout waits for the size to stop changing (80 ms, or as long as the last layout took, up to 250 ms), 40 ms when the new size is already cached, and never more than a second after the first event of a drag, so the text does not stay stretched through a long drag.
- Everything else (other chapters, search, speech) is still built when something asks for it, never ahead of time, and the cache holds three laid-out chapters.

## Right-to-left books

`EpubBook::rtl()` is true when the package says `<spine page-progression-direction="rtl">`, or, when it says nothing (or "default"), when the first readable document has `dir="rtl"` on `<html>` or `<body>`. An explicit `ltr` wins. For such a book (`reader.rtl`):

- Text runs and aligns right to left (the document's default text direction is set when it is built).
- Keys: Left is forward and Right is back (Ctrl+Left and Ctrl+Right move chapters the same way); Page Up, Page Down, Space and the bracket keys keep their meaning. In scroll mode nothing is mirrored (no page sides).
- Pointer: a tap on the left side (or, in two pages, the left page) goes forward, the right side back; a swipe to the right goes forward and one to the left goes back. The phone's page uses the same stage, so it follows too.
- Two pages: the first page of a pair is the right one, the second the left (`slotX()`, `hitTest()` and `charRect()` know it), and the page-turn slide runs the other way.

## Keyboard

All keys need the reader to be the page on show, a book open, and no popup open. They do nothing while a text field has the focus (the search box, a note), so typing a search never turns a page. Toolbar buttons do not keep the focus after a click (`focusPolicy: TabFocus`), so the keys keep working after you use the mouse; Space still presses a button you reached with Tab.

| Keys | Action |
| --- | --- |
| Left, Right, Page Up, Page Down | Previous or next page; in scroll mode a screenful (a line of overlap stays) |
| Space | Play or pause the audiobook (the player owns it everywhere; the reader never pages with it) |
| Up, Down | Scroll mode: three lines. Page modes: previous or next page |
| Home, End | Start or end of the chapter |
| Ctrl+Home, Ctrl+End | Start or end of the book |
| Ctrl+Left, Ctrl+Right, `[`, `]` | Previous or next chapter (plain ebooks; see below). Previous goes to the top of the current chapter first, then to the one before |
| Ctrl+F, F3 / Ctrl+G, Shift+F3 | Search, next match, previous match |
| Ctrl+B | Bookmark this page |
| Alt+Left | Back after a link |
| Ctrl+C | Copy the selection |
| Ctrl+Plus, Ctrl+Minus | Text size |
| `?`, F1 | The shortcut list |
| Escape | Close a popup; else close search; else clear the selection; else leave the reader |

The list is in the reader: **Aa**, then **Keyboard shortcuts**, or press `?` or F1. Each row is announced as "keys: what it does" by a screen reader.

### Where the reader and the player share a key

The player has global keys for Space (play and pause), Ctrl+Left and Ctrl+Right (skip), `[` and `]` (speed). Two shortcuts with the same key cancel each other in Qt, so who owns a key depends on what is open:

- **A plain ebook** (no audio; the reader page shows an ebook item): the reader owns Ctrl+Left, Ctrl+Right, `[` and `]`. Space is play/pause on every page; page with Left, Right, Page Up and Page Down.
- **Read Along** (audiobook with its text, the page follows the audio): the player keeps those keys, because the audio drives the pages. Space plays and pauses, and the player's own N and P (chapters) move the audio, which the reader follows. Left, Right, Page Up and Page Down page by hand as before (which pauses follow mode).
- While **Listen** (text to speech) is reading, Space pauses and resumes the speech (`ReaderListen.qml`), as before.

## Tests

- `tests/reader/tst_modes.cpp` (ctest `reader_modes`, needs no display): settings persistence and defaults, the phone path staying paged, spread fallback when narrow, pairing, selection and rectangles in the two columns, drawing both pages, the mark on the empty page after an odd chapter, Start chapters on a right page (blank left page, pairs, persistence), scroll offsets, scrollbar fractions, the saved location and resize in scroll mode, search, selection, highlights and bookmarks in scroll mode, auto-scroll while dragging a selection, the selection bar's rectangle when the selection is off screen, speech following only when out of view, chapter and book moves in all three modes, switching modes keeping the place, and paged behaviour unchanged.
- `tests/reader/tst_perf.cpp` (`reader_perf`): rotating a big book and back (the second rotation must be quick and keep the place) and a burst of resize events; the limits are generous and print the timings.
- `tests/reader/tst_rtl.cpp` (`reader_rtl`): detection (spine direction, `dir`, an explicit ltr), text alignment, spread order and selection, a left-to-right book untouched. The books are built in memory by `tests/reader/epub_maker.h`.
- `tests/reader/tst_ui_page.cpp` (`reader_ui_page`): the real `ReaderView` on the real controller in scroll mode: wheel, click, Down, End, Home, Space, Shift+Space, Ctrl+End, and the keys staying quiet while the search field has focus.
- `mockups/tests/tst_reader_keys.qml` (`bash mockups/tests/run.sh`): which reader call each key makes, key ownership in plain ebooks and Read Along, quiet while typing or in a popup, the wheel in each mode, the scroll bar, the shortcut list, the layout and animation controls, the narrow-window fallback, the animation running only when asked, a held key cancelling it, Reduce motion (setting, Theme, no animation), mirrored keys, taps and swipes for right-to-left books, the Start chapters on a right page check box and the Settings toggle.

## Limits

- Two pages needs about a 1130 px wide window with the sidebar open.
- Scroll mode has no momentum of its own (only what the trackpad sends), and it shows one chapter at a time: there is no continuous surface across chapter files.
- A relayout still lays out the whole chapter before showing it (a chapter of 500 pages takes about 120 ms; the page count has to be right at once, so the page is not shown ahead of the rest). The cache makes returning to a size instant, but the first visit to a new size pays that. A document with images is rebuilt for a new size because its images are fitted to the viewport.
- Auto-scroll while dragging a selection works in scroll mode only; in the paged layouts a drag stays on its page.
- Reduce motion covers the app's own animations; Qt Quick Controls' popup transitions and the phone's sheets are not tied to it, and the phone's Settings page has no switch (the desktop Settings does; the phone follows the saved preference once it is set).
- Right-to-left support follows the book's declaration; it does not guess from the language or the text, a mixed-direction book gets one direction for all chapters, and vertical writing (`writing-mode`) is not supported.
