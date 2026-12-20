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

`ReaderController` lays the chapter out for one column (`(width - 48) / 2`) and `renderPage()` draws page `n` on the left and `n + 1` on the right into one image, with a 48 px gutter. Pairs are always (0, 1), (2, 3), ... inside a chapter, so the pairing is stable: a chapter starts on the left page of its first pair, `nextPage` and `prevPage` move by two, and going back from the start of a chapter lands on the last pair of the previous one. A chapter with an odd number of pages ends with one page and an empty right side. Selection, links, highlights, search marks and the selection bar work in both columns (`hitTest` and `charRect` know which column a point or character is in). A click on the left page goes back, on the right page forward.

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
- **Selection and highlights**: unchanged. A selection is kept when you scroll; the Copy, Highlight and Note bar hides while the selection is out of sight.
- **Page numbers**: "Page x of y" shows the page that holds the first visible character.
- **Chapter boundaries**: the wheel never leaves the chapter by itself, but a few more notches past the end (or start) carry on into the next (previous) chapter, as does the next-page key at the bottom.

### Page-turn animation

Section **Page turn** of the same popover: None (default), Slide or Fade. It applies to the page and two-page layouts (the choice is hidden while scrolling) and is a short (180 ms) entrance of the new page: it slides in from the side it comes from, or fades in. It is only about the page area; the old page is not drawn while the new one arrives. The app has no reduced-motion setting, so there is nothing to follow; the default is None.

## Keyboard

All keys need the reader to be the page on show, a book open, and no popup open. They do nothing while a text field has the focus (the search box, a note), so typing a search never turns a page. Toolbar buttons do not keep the focus after a click (`focusPolicy: TabFocus`), so the keys keep working after you use the mouse; Space still presses a button you reached with Tab.

| Keys | Action |
| --- | --- |
| Left, Right, Page Up, Page Down | Previous or next page; in scroll mode a screenful (a line of overlap stays) |
| Space, Shift+Space | Next or previous page (plain ebooks; see below) |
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

- **A plain ebook** (no audio; the reader page shows an ebook item): the reader owns Space, Shift+Space, Ctrl+Left, Ctrl+Right, `[` and `]`.
- **Read Along** (audiobook with its text, the page follows the audio): the player keeps those keys, because the audio drives the pages. Space still plays and pauses, Shift+Space goes to the previous page, and the player's own N and P (chapters) move the audio, which the reader follows. Left, Right, Page Up and Page Down page by hand as before (which pauses follow mode).
- While **Listen** (text to speech) is reading, Space pauses and resumes the speech (`ReaderListen.qml`), as before.

### Right-to-left books

The app has no right-to-left handling in the reader (text direction of the chapter comes from the layout engine, but the page order and the arrow keys are not mirrored), so Left is always "previous" and Right is always "next".

## Tests

- `tests/reader/tst_modes.cpp` (ctest `reader_modes`, needs no display): settings persistence and defaults, the phone path staying paged, spread fallback when narrow, pairing, selection and rectangles in the two columns, drawing both pages, scroll offsets, scrollbar fractions, the saved location and resize in scroll mode, search, selection, highlights and bookmarks in scroll mode, speech following only when out of view, chapter and book moves in all three modes, switching modes keeping the place, and paged behaviour unchanged.
- `tests/reader/tst_ui_page.cpp` (`reader_ui_page`): the real `ReaderView` on the real controller in scroll mode: wheel, click, Down, End, Home, Space, Shift+Space, Ctrl+End, and the keys staying quiet while the search field has focus.
- `mockups/tests/tst_reader_keys.qml` (`bash mockups/tests/run.sh`): which reader call each key makes, key ownership in plain ebooks and Read Along, quiet while typing or in a popup, the wheel in each mode, the scroll bar, the shortcut list, the layout and animation controls, the narrow-window fallback and the animation running only when asked.

## Limits

- Dragging a selection past the top or bottom of the window in scroll mode extends it to the window's edge; there is no auto-scroll while dragging. Scroll, then extend the selection.
- Two pages needs about a 1130 px wide window with the sidebar open.
- Scroll mode has no momentum of its own (only what the trackpad sends), and it shows one chapter at a time: there is no continuous surface across chapter files.
- The page-turn animation only plays for the incoming page.
