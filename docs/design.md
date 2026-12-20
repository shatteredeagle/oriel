# UI design notes

The interface is plain Qt Quick Controls on the system style (Fusion where no platform style exists; main.cpp picks macOS / Windows / Fusion). It should look like it belongs on the desktop it runs on. Reference feel: Apple Books / Music, KDE apps.

## Rules followed

1. **System colours only.** Every colour comes from the style palette (`palette.*` in Controls) or `SystemPalette` through `qml/components/Theme.qml`. Light and dark follow the OS and so does the accent. The only colours outside the palette are the placeholder cover tints (content, not chrome) and the inline error red, which always comes with a bordered box and text.
2. **System fonts.** No font files, no font family set anywhere. Sizes are multiples of the system point size (`Theme.smallPt`, `basePt`, `titlePt`).
3. **No decoration.** No gradients, glow, blur, drop shadows, emoji or icon fonts. Covers sit on the content background with a 1 px edge so pale covers stay visible; real covers are the only imagery.
4. **Own icons, one stroke weight.** Transport and toolbar glyphs are SVG path data drawn by `Glyph.qml` in the text colour (24 px grid, 1.8 px round-cap strokes): play, pause, skip (with the configured seconds inside), grid, list, sort, search, moon, chapters, bookmark, download, trash, check, chevrons, close. They need no icon theme, so Windows, macOS and Linux get the same set.
5. **Desktop layout.** Source list on the left (Library, Continue Listening, Authors, Series, then Downloads under "On this device", then Settings), toolbar with title and count, sort menu, view switch and search, content, and a standard transport bar at the bottom. Below 760 px the source list moves into a drawer and the transport bar turns into three rows. Below 820 px Now Playing becomes one column with a Chapters / Bookmarks switch. The list view drops Progress below 620 px (the percentage moves under the title) and Narrator below 900 px.
6. **Tables where data is tabular.** The list view has real columns with right-aligned numbers, tabular figures for times (`font.features: tnum`), a thin progress line (`ThinProgress`), and clickable column headers that sort (arrow on the active one), the way Finder and Music do. The Authors and Series pages are tables too: a strip of up to four covers, name, context line (series an author writes / authors of a series), book count with "n finished", total length.
7. **Sort and libraries.** A Sort button in the toolbar opens a menu (Title, Author, Series, Date Added, Progress, Duration; Ascending / Descending) with checkmarks, the way a native menu shows state. The choice is remembered. Opening a series switches to series order (#1, #2, ...) and restores the previous sort when the filter is cleared. A series page starts with a header banner (`SeriesHeader`, shared by desktop and phone): cover fan, name, authors, book count, total time, ebook count, "n of m finished" with a progress bar, a Start series / Continue button for the next unfinished volume (the same path a tile takes; on the phone it opens the full player and does not play) and an order switch. It is the grid's or list's header, so it scrolls with the books; volumes run by series number, unnumbered ones last. A library switcher (a pop-up button above the source list) appears only when the server has more than one library, and then the toolbar title shows the library's name.
8. **Context menu.** Right click (or the Menu key) on a book: Play, Download / Cancel Download / Remove Download, Show Books by the author, Show Series. Entries that the backend cannot do are removed, not greyed.
9. **Downloads.** A real page: summary line ("5 books · 5.1 GB on this device") with Remove All… (confirmation dialog), one row per book with cover, state text ("Downloaded · 1.1 GB", "Downloading · 42% of 1.5 GB" with a progress line, "Waiting", "Download failed" with Retry) and a trash / cancel button. Delete removes the selected row. Empty state with a short explanation and Browse Library. A small download mark sits next to the duration of downloaded books in grid and list.
10. **Settings.** A native form (labels right-aligned beside controls, single column when narrow): Account (server, user, Sign Out… with a confirmation dialog), Playback (default speed, skip back, skip forward, default sleep timer), Storage (downloads size, cache size limit, cache used, Clear Cache), Appearance, Keyboard Shortcuts (the full list, so there is one place to look), About (version, MIT licence with the full text in a dialog, a line that the app is an independent client).
11. **Keyboard first.** Everything reachable by Tab. Tab stops: toolbar, source list (one stop; Up / Down change page like a native source list), content list or grid (one stop, arrows move, Return opens, Menu key opens the context menu), transport bar. Playback keys: Space play / pause; J / K and Ctrl+Left / Ctrl+Right skip back / forward by the configured seconds; Left / Right do the same on the Now Playing page only (elsewhere they move through grid and lists); [ and ] step the speed; P / N previous / next chapter (also Ctrl+[ / Ctrl+]); Ctrl+B bookmark; Ctrl+T start or cancel the default sleep timer. Navigation: Ctrl+N Now Playing, Ctrl+F search, Ctrl+1..5 pages, Ctrl+, Settings, Ctrl+G grid, Ctrl+Shift+L list, Esc clears search. Plain-key shortcuts do not fire while a text field has focus, and Space is left alone when a button or combo box is focused so it can press it. In the bookmark list: Return goes there, Delete removes, F2 renames.
12. **Accessible names.** Every icon-only button has a tooltip that doubles as `Accessible.name`; slider, lists, rows, column headers and covers have names that read as sentences ("Dune Messiah, by Frank Herbert, 45% - 4 h 56 m left, downloaded"). A source check (`mockups/tests/a11y_lint.py`) fails when a button, slider, combo box, text field or row delegate lacks one, and a runtime test checks every glyph button on every page.
13. **Honest empty and error states.** No results, nothing in progress, no downloads, downloads unavailable, nothing playing, no bookmarks, and four login errors (missing address, missing scheme, wrong credentials, unreachable server) each have a specific message.

## Data seam

Screens use only the names in SPEC.md. `AppWindow.qml` has three properties: `library`, `player`, `session`.

- `qml/Main.qml` is the app entry; it passes the C++ context properties in.
- `qml/mock/MockMain.qml` is the development entry; it passes `MockLibrary` (a `ListModel` with the `abp::LibraryModel` roles, 67 books generated from `fixtures/library-items.json`), `MockPlayer` (same properties and invokables as `abp::PlayerController`, a clock instead of audio, synthetic chapters) and `MockSession`.
- Search, "continue" and author/series filters run in QML (`FilteredModel`, a `DelegateModel` with a group) so they work on any `QAbstractItemModel`; nothing needs a proxy model in C++. Sorting is the model's job (`sortKey`, `sortDescending`), the UI only sets it.
- Covers: `CoverImage` shows `coverUrl` when it loads, else a solid tint with the title set in type (a single initial below 60 px). That is also the real fallback for books without a cover.
- `AppWindow` has four object properties: `library`, `player`, `session`, `downloads` (null when the backend has none), and owns a `Prefs` object (default speed, skip seconds, sleep default, cache limit, sort; persisted through QtCore Settings when the app has an organisation name).

Things not in the contract yet (libraries, downloads, bookmark edit, `bookId`, `SortDuration`) are listed in `docs/contract-requests.md`; the UI hides what the backend cannot do. The mock layer implements all of them with the proposed names, so every screen can be rendered and tested.

## Real data

`mockups/gen_mock_data.py` writes a synthetic library (67 public-domain books with invented narrators, ids and cover tiles) to `fixtures/library-items.json`, `qml/mock/MockData.js` and `mockups/covers/` (34 procedurally drawn JPEG tiles, flat colour plus title type, no artwork). The books without a cover tile keep the typographic placeholder, so the renders show both cases. Progress and finished flags are derived from list position, so renders are reproducible.

## Reproducing the mockups

```
mockups/render.sh              # regenerates mock data, builds the harness, writes every PNG (37 scenes, light and dark) into mockups/
mockups/render.sh now-playing-light   # one scene
mockups/tests/run.sh           # accessibility source check + 29 behaviour tests against the mock layer (qmltestrunner)
```

Both run offscreen with the software renderer under `nice -n 19 ionice -c3`, `-j2`. The harness (`mockups/render/main.cpp`) loads `qml/mock/MockMain.qml`, sets state through the window's properties and saves `grabWindow()`. The offscreen platform has no desktop theme, so for dark scenes it sets a dark application palette (and copies it to the window palette) to stand in for a dark OS; the QML is not aware of it. `render.sh` fails if Qt logs any QML warning.

## Critique rounds

Each round: render, open the PNGs, list what looks wrong, fix, render again.

**Round 1 (first full render)**
- Dark renders were identical to light. The offscreen platform ignores `setColorScheme`; the harness now sets the palette itself. The first dark pass then showed black labels on dark and a white toolbar, because Controls read the window palette, not the application one; the harness now sets both.
- A grid cell and a list row were pre-selected on load, which looked like a stuck highlight. `currentIndex` starts at -1.
- Six pixel title type on 36 px list covers was illegible noise. Small covers now show a single initial.
- Transport bar showed 0:00 and a paused book at the start; the mock now opens at 38 % so the bar and Now Playing look lived in.

**Round 2**
- Login was a narrow stacked column with labels above fields in the middle of a large empty window; it looked like a web sign-in form. It is now a desktop form (labels right-aligned beside fields, 460 px wide), with a single-column fallback when narrow. Prefilled values reset when the screen is shown again.
- The toolbar shrank on pages with no buttons (Authors), so the title jumped. Toolbar height is fixed at 44.
- Authors/Series rows had no header and a large gap between name and numbers; added a header row matching the library table.
- Narrow transport bar: info text touched the slider. Added row spacing.
- Narrow Now Playing used `TabBar`, whose selected state is nearly invisible in Fusion dark. Replaced with a two-segment control using `highlighted` buttons.
- The chapter list did not scroll to the current chapter when the page was created before a seek; it now centres on show and follows chapter changes unless the user is scrolling.
- Grid captions: title back to normal-size semibold, author and status in secondary colour; "Sign Out..." lost its ellipsis because it does not open a dialog; the static "Skip buttons" row in Settings was removed because it was not a setting; the chapter glyph was 2 px bigger than the moon and is now the same optical size.

**Round 3 (after wiring to the real contract)**
- `qml/Main.qml` could not bind `library: library` (the property shadows the context property), so it reads the context properties in a wrapper object first.
- Real `PlayerController` has no `bookId`, bookmarks or `addBookmark`; those controls hide instead of throwing.
- Singleton `Theme` needs a one-line CMake property from the build lane (see contract requests).

**Round 4 (cover tiles, 107-title demo library, new screens; 33 scenes opened one by one)**
- The first list render had author and narrator columns drifting from row to row and headers that did not line up. A nested `RowLayout` in the Duration cell counted as "fill width" and took part of the slack. It now has `fillWidth: false`; the columns are straight again.
- At 480 px the title column was squeezed to nothing (fixed columns added up to more than the window). Below 620 px the list now drops the Progress column, shrinks Author, and puts "45%" or "Finished" on the second line under the title.
- The library list opened with its first row selected, because the list grabbed focus at start-up and selected row 0. The list no longer takes initial focus; Tab into it selects the first row.
- The sort menu showed neither Ascending nor Descending ticked: `autoExclusive` treated all menu items as one group. Two `ActionGroup`s fixed it.
- The book menu elided the author's name because the menu was measured before its text was set; it has a fixed 290 px width now.
- Menus left open by one render appeared in the next (a library switcher on Now Playing). The harness closes them between scenes.
- Now Playing: the current chapter was half hidden under the heading when the page opened (centred before the list had its height). It re-centres when the height changes. The Download control was a lone grey button; it is now a status line ("Downloaded") with a flat Remove action.
- Authors / Series: four 44 px placeholder covers carrying three lines of 5 px type were noise. Placeholders show an initial below 60 px.
- Narrow Now Playing: the selected Chapters / Bookmarks segment was a faint outline in dark; it is filled with the accent colour now.

**Round 5 (after the fixes, light and dark side by side)**
- Grid, list and the series detail look like a library: covers carry the page and the text is quiet. Dark is as good as light. Nothing reads as a dashboard.
- The Settings form was tight vertically (rows 4 px apart) and read as a list of labels; rows now have 10 px and sections 14 px more. "Qt undefined" in About came from a property that does not exist in Qt 6; it prints the platform instead.
- Still uneven: books without a cover tile (33 of 67 here) are solid tinted tiles next to drawn covers. That is only the mock; a real library fetches every cover. Placeholders are deliberately plain.

## Still not great

- Not every book in the renders has a cover (34 of 67 have a generated tile); the placeholder tiles stand in for the rest.
- The Now Playing left column leaves empty space under the metadata on tall windows. Left as is; filling it with decoration would break the rules above.
- Only Fusion was rendered. macOS and Windows styles will change control shapes (the sort button, segmented switch, combo boxes), not the layout; not verified here. Plain-key shortcuts and the Menu key were not exercised with a real keyboard, only registration and the functions behind them are tested.
- The Authors and Series strips show the first four covers in list order, not the most recent; whether that is the right choice needs real use.
- The sidebar has no icons by choice. If it feels bare in use, add `Glyph` icons rather than a theme icon set.
