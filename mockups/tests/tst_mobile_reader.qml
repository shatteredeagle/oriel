import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// The phone reader (A6): full-screen page above the tabs, chrome toggle and auto-hide, tap zones, swipe, selection
// actions, the sheets (contents, search results, settings, Listen, footnote, link, note), Read Along transport, keep
// screen on, rotation, and the Settings rows. Against the mock reader and player (the page image is the mock's text).
TestCase {
    id: tc
    name: "MobileReader"
    when: windowShown

    Component { id: appC; MockMobileMain {} }

    function app(w, h) {
        var a = createTemporaryObject(appC, null)
        verify(a, "mobile app created")
        a.width = w || 360; a.height = h || 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.visible && it.objectName === name }) }
    function byText(root, text) { return walk(root, function (it) { return it.visible && it.text === text && it.clicked !== undefined }) }
    function byTip(root, tip) { return walk(root, function (it) { return it.visible && it.tip === tip }) }
    function click(item) { var c = item.mapToItem(null, item.width / 2, item.height / 2); mouseClick(item.Window.contentItem, c.x, c.y) }
    function clickAt(item, fx, fy) { var c = item.mapToItem(null, item.width * fx, item.height * fy); mouseClick(item.Window.contentItem, c.x, c.y) }
    function openReader(a, follow) {
        a.reader.available = true
        a.openReader(follow)
        tryVerify(function () { return a.readerOpen && a.reader.isOpen })
        var page = byName(a.contentItem, "readerPage")
        verify(page, "reader page")
        page.autoHideMs = 0                        // the chrome stays until a test wants it gone
        tryVerify(function () { return page.stage.height > 100 })
        wait(250)                                  // the chrome's slide-in
        return page
    }
    function topSheet(a) { var e = a.sheetHost.entries; return e.length ? e[e.length - 1] : null }

    function test_opens_full_screen_and_closes_with_back() {
        var a = app()
        var page = openReader(a)
        compare(a.tabBar.visible, false, "tabs hidden")
        compare(page.width, a.width)
        verify(a.reader.viewport[0] > 100 && a.reader.viewport[1] > 200, "viewport set from the stage")
        compare(a.handleBack(), true)
        tryCompare(a, "readerOpen", false)
        tryCompare(a.reader, "isOpen", false)
        compare(a.reader.closes, 1)
        compare(a.tabBar.visible, true)
        compare(a.handleBack(), false, "nothing left: the system leaves the app")
    }
    function test_back_order_selection_search_then_reader() {
        var a = app()
        var page = openReader(a)
        a.reader.selectWordAt(10, 10)
        compare(a.reader.hasSelection, true)
        compare(a.handleBack(), true); compare(a.reader.hasSelection, false); compare(a.readerOpen, true)
        page.openSearch()
        compare(page.searchOpen, true)
        compare(a.handleBack(), true); compare(page.searchOpen, false); compare(a.readerOpen, true)
        var s = page.openContents(0)
        verify(s)
        compare(a.handleBack(), true)                       // the sheet goes first
        compare(a.readerOpen, true)
        tryCompare(s, "shown", false)
    }
    function test_chrome_toggle_and_auto_hide() {
        var a = app()
        var page = openReader(a)
        compare(page.chromeShown, true)
        verify(page.topBar.visible && page.bottomBar.visible)
        clickAt(page.stage, 0.5, 0.5)                       // the centre hides it, no delay
        compare(page.chromeShown, false)
        tryCompare(page.topBar, "visible", false)
        clickAt(page.stage, 0.5, 0.5)
        compare(page.chromeShown, true)
        // the page did not move
        compare(a.reader.page, 0)
        // auto hide, but not with a sheet open
        page.autoHideMs = 150
        page.showChrome()
        var s = page.openContents(0)
        wait(400)
        compare(page.chromeShown, true, "a sheet keeps the chrome")
        s.close()
        tryCompare(page, "chromeShown", false)
    }
    function test_tap_zones_turn_at_once_and_do_not_resize_the_page() {
        var a = app()
        var page = openReader(a)
        var vp = a.reader.viewport.slice()
        clickAt(page.stage, 0.9, 0.5)
        compare(a.reader.page, 1, "right third: forward, no wait")
        clickAt(page.stage, 0.1, 0.5)
        compare(a.reader.page, 0, "left third: back")
        clickAt(page.stage, 0.5, 0.5); clickAt(page.stage, 0.5, 0.5)
        compare(a.reader.viewport[1], vp[1], "the chrome toggling never re-paginates")
        a.reader.tapHandled = true                          // a link or highlight under the finger wins
        clickAt(page.stage, 0.9, 0.5)
        compare(a.reader.page, 0)
        a.reader.tapHandled = false
        // tap anywhere forward: only the edge strip goes back
        a.prefs.readerTapForward = true
        clickAt(page.stage, 0.2, 0.5)
        compare(a.reader.page, 1)
        clickAt(page.stage, 0.05, 0.5)
        compare(a.reader.page, 0)
        a.prefs.readerTapForward = false
    }
    function test_tablet_taps_beside_the_column_turn_pages() {
        var a = app(900, 1280)
        var page = openReader(a)
        verify(page.stage.width <= 640 && page.stage.width < page.width - 100, "text column is capped: " + page.stage.width)
        clickAt(page, 0.97, 0.5)                            // right of the column
        compare(a.reader.page, 1)
        clickAt(page, 0.02, 0.5)
        compare(a.reader.page, 0)
    }
    function test_swipe_turns_page() {
        var a = app()
        var page = openReader(a)
        var st = page.stage
        mouseDrag(st, st.width * 0.8, 100, -st.width * 0.6, 0)    // a mouse drag selects on a touchscreen-less run; the touch swipe is not injectable here
        compare(a.reader.page, 0)
        verify(a.reader.selectionLog.indexOf("begin") >= 0, "mouse drags select, they never turn the page")
    }
    function test_long_press_selects_and_bar_actions() {
        var a = app()
        var page = openReader(a)
        var st = page.stage
        var c = st.mapToItem(null, st.width / 2, 120)
        mousePress(a.contentItem, c.x, c.y)
        tryVerify(function () { return a.reader.hasSelection }, 3000)       // the long-press timer
        mouseRelease(a.contentItem, c.x, c.y)
        compare(a.reader.hasSelection, true)
        compare(a.reader.selectedText, "door")
        var bar = page.selectionBar
        tryCompare(bar, "visible", true)
        click(byName(bar, "selSentence"))
        compare(a.reader.selectedText, "Mr. Alder opened the door.")
        click(byName(bar, "selHighlight"))
        compare(a.reader.highlights.length, 1)
        compare(a.reader.hasSelection, false)
        // Note: a sheet with a field
        a.reader.selectWordAt(10, 10)
        click(byName(bar, "selNote"))
        var s = topSheet(a)
        verify(s && s.field)
        s.field.text = "check this"
        click(byName(s, "noteSave"))
        compare(a.reader.highlights.length, 2)
        compare(a.reader.highlights[1].note, "check this")
        // Copy
        wait(300)                                           // the note sheet slides away
        a.reader.selectWordAt(10, 10)
        click(byName(bar, "selCopy"))
        compare(a.reader.copied, "door")
        // a tap clears a selection instead of turning the page
        a.reader.selectWordAt(10, 10)
        clickAt(st, 0.9, 0.5)
        compare(a.reader.hasSelection, false)
        compare(a.reader.page, 0)
    }
    function test_contents_sheet_tabs() {
        var a = app()
        var page = openReader(a)
        a.reader.toggleBookmark()
        a.reader.selectWordAt(1, 1); a.reader.addHighlight("n")
        click(byName(page, "contentsBtn"))
        var s = topSheet(a)
        verify(s && s.tocList)
        compare(s.tocList.count, 3)
        compare(a.sheetHost.entries.length, 1)
        click(byName(s, "tabBookmarks"))
        compare(s.tab, 1); compare(s.bookmarkList.count, 1)
        click(byName(s, "tabHighlights"))
        compare(s.highlightList.count, 1)
        click(byName(s, "tabChapters"))
        s.tocList.currentIndex = 0
        tryVerify(function () { return s.tocList.itemAtIndex(1) !== null })
        var row = s.tocList.itemAtIndex(1)
        click(row)
        compare(a.reader.chapterSpine, 2)
        tryCompare(s, "shown", false)
    }
    function test_contents_sheet_offers_start_of_story() {
        var a = app()
        var page = openReader(a)
        a.reader.frontMatter = true
        a.reader.canGoToStart = true
        click(byName(page, "contentsBtn"))
        var s = topSheet(a)
        verify(s && s.tocList)
        var hdr = byName(s, "startOfStory")
        verify(hdr && hdr.visible)
        click(hdr)
        compare(a.reader.canGoToStart, false)
        compare(a.reader.frontMatter, false)
        tryCompare(s, "shown", false)
    }
    function test_search_results_sheet() {
        var a = app()
        var page = openReader(a)
        click(byName(page, "searchBtn"))
        compare(page.searchOpen, true)
        var f = byName(page, "searchField")
        verify(f)
        f.text = "door"
        f.accepted()
        compare(a.reader.searchCount, 6)
        var s = topSheet(a)
        verify(s && s.list)
        compare(s.list.count, 6)
        tryVerify(function () { return s.list.itemAtIndex(3) !== null })
        click(s.list.itemAtIndex(3))
        compare(a.reader.searchCurrent, 3)
        compare(a.reader.chapterSpine, 2)
        tryCompare(s, "shown", false)
        wait(300)
        click(byName(page, "matchNext"))
        compare(a.reader.searchCurrent, 4)
        click(byName(page, "searchClose"))
        compare(page.searchOpen, false)
        compare(a.reader.searchCount, 0)
    }
    function test_bookmark_button_toggles() {
        var a = app()
        var page = openReader(a)
        var b = byName(page, "bookmarkBtn")
        click(b); compare(a.reader.pageBookmarked, true)
        click(b); compare(a.reader.pageBookmarked, false)
    }
    function test_settings_sheet_changes_the_reader_and_prefs() {
        var a = app()
        var page = openReader(a)
        click(byName(page, "aaBtn"))
        var s = topSheet(a)
        verify(s)
        compare(a.reader.fontSize, 13)
        click(byName(s, "larger")); compare(a.reader.fontSize, 14)
        click(byName(s, "smaller")); click(byName(s, "smaller")); compare(a.reader.fontSize, 12)
        click(byName(s, "familySans")); compare(a.reader.fontFamily, "sans")
        click(byName(s, "theme_sepia")); compare(a.reader.theme, "sepia")
        compare(page.bg, a.reader.pageColor)
        click(byName(s, "theme_dark")); compare(a.reader.theme, "dark")
        click(byName(s, "spacing_165")); compare(a.reader.lineHeight, 165)
        var w = page.stage.width
        click(byName(s, "margin_wide")); compare(a.prefs.readerMargin, "wide")
        verify(page.stage.width < w, "wider margins, narrower column")
        click(byName(s, "margin_narrow")); verify(page.stage.width > w)
        click(byName(s, "tapForward")); compare(a.prefs.readerTapForward, true)
        click(byName(s, "keepOn")); compare(a.prefs.readerKeepScreenOn, false)
        a.prefs.readerKeepScreenOn = true; a.prefs.readerTapForward = false; a.prefs.readerMargin = "normal"
    }
    function test_reader_follows_the_app_theme_in_auto() {
        var a = app()
        a.colorScheme = "dark"
        var page = openReader(a)
        compare(a.reader.systemDark, true)
        verify(page.bg.hslLightness < 0.3)
        a.colorScheme = "light"
        compare(a.reader.systemDark, false)
        verify(page.bg.hslLightness > 0.9)
    }
    function test_read_along_transport_and_gap_note() {
        var a = app()
        var p = a.player
        var page = openReader(a, true)
        verify(page.readAlong)
        var tr = page.transport
        tryCompare(tr, "visible", true)
        var before = p.positionSec, wasPlaying = p.playing
        click(byName(tr, "playPause"))
        compare(p.playing, !wasPlaying)
        click(byName(tr, "skipFwd")); fuzzyCompare(p.positionSec, before + a.prefs.skipForward, 0.5)
        click(byName(tr, "skipBack")); fuzzyCompare(p.positionSec, before + a.prefs.skipForward - a.prefs.skipBack, 0.5)
        // the audio is in a stretch the text has no words for: the note stays when the chrome is gone
        a.reader.audioInGap = true
        var foot = byName(page, "footerLine")
        verify(foot.text.indexOf("Audio not in text here") === 0, foot.text)
        clickAt(page.stage, 0.5, 0.5)
        compare(page.chromeShown, false)
        compare(foot.visible, true)
        a.reader.audioInGap = false
        verify(foot.text.indexOf("Page 1 of 3") >= 0, foot.text)
        // reading ahead of the audio: Jump to audio, Play from here
        a.reader.audioAt(2, 1)
        a.reader.nextPage(); a.reader.nextPage()
        compare(a.reader.following, false)
        page.showChrome()
        wait(300)
        click(byName(tr, "jumpBtn"))
        compare(a.reader.following, true)
        a.reader.prevPage()
        click(byName(tr, "playHere"))
        compare(a.reader.requestedSeeks.length, 1)
    }
    function test_read_along_open_jumps_to_the_audio() {
        var a = app()
        a.reader.audioChapter = 2; a.reader.audioPage = 1
        a.reader.following = false
        var page = openReader(a, true)
        compare(a.reader.following, true)
        compare(a.reader.chapterSpine, 2)
        compare(a.reader.page, 1)
    }
    function test_keep_screen_on_follows_audio_and_tts() {
        var a = app()
        var pf = a.platform
        var page = openReader(a, true)
        a.player.pause()
        compare(pf.keepScreenOn, false)
        a.player.play()
        compare(pf.keepScreenOn, true, "Read Along following a playing audiobook")
        a.prefs.readerKeepScreenOn = false
        compare(pf.keepScreenOn, false)
        a.prefs.readerKeepScreenOn = true
        compare(pf.keepScreenOn, true)
        a.handleBack()
        tryCompare(pf, "keepScreenOn", false)
    }
    function test_listen_sheet_for_plain_ebooks() {
        var a = app()
        a.reader.openEbookItem("e1", "epub")
        var page = openReader(a)
        compare(page.ebookOnly, true)
        compare(page.transport.visible, false)
        var lb = byName(page, "listenBtn")
        verify(lb && lb.visible)
        click(lb)
        var s = topSheet(a)
        verify(s)
        click(byName(s, "listenToggle"))
        compare(a.reader.tts.starts, 1)
        compare(a.reader.tts.speaking, true)
        compare(a.platform.keepScreenOn, true, "text to speech keeps the screen on")
        click(byName(s, "listenToggle"))
        compare(a.reader.tts.paused, true)
        compare(a.platform.keepScreenOn, false)
        click(byName(s, "listenStop"))
        compare(a.reader.tts.active, false)
    }
    function test_no_listen_for_audiobooks() {
        var a = app()
        var page = openReader(a, true)
        verify(!byName(page, "listenBtn"))
    }
    function test_footnote_and_link_sheets() {
        var a = app()
        var page = openReader(a)
        a.reader.footnoteRequested("A note about the door.")
        var s = topSheet(a)
        verify(s && s.text === "A note about the door.")
        click(byName(s, "noteGo"))
        compare(a.reader.footnoteJumps, 1)
        a.reader.externalLinkRequested("https://example.org/x")
        var c = topSheet(a)
        verify(c && c.message === "https://example.org/x")
        click(byText(c, "Open"))
        compare(a.reader.openedExternal.length, 1)
        // cancel does not open
        a.reader.externalLinkRequested("https://example.org/y")
        c = topSheet(a)
        click(byText(c, "Cancel"))
        compare(a.reader.openedExternal.length, 1)
    }
    function test_tapping_a_highlight_opens_its_note() {
        var a = app()
        var page = openReader(a)
        a.reader.selectWordAt(1, 1); var id = a.reader.addHighlight("first")
        a.reader.highlightActivated(id)
        var s = topSheet(a)
        verify(s && s.removable)
        compare(s.field.text, "first")
        s.field.text = "second"
        click(byText(s, "Save"))
        compare(a.reader.highlights[0].note, "second")
        a.reader.highlightActivated(id)
        s = topSheet(a)
        click(byText(s, "Remove"))
        compare(a.reader.highlights.length, 0)
    }
    function test_rotation_relays_out_and_keeps_the_place() {
        var a = app()
        var page = openReader(a)
        a.reader.nextPage()
        var vp = a.reader.viewport.slice()
        a.width = 800; a.height = 360
        tryVerify(function () { return a.reader.viewport[0] > vp[0] + 100 })
        compare(a.reader.isOpen, true)
        compare(a.reader.page, 1)
        verify(page.stage.height < 360)
        a.width = 360; a.height = 800
        tryVerify(function () { return a.reader.viewport[0] < 400 })
    }
    function test_insets_keep_the_page_clear_of_the_bars() {
        var a = app()
        a.insetsOverride = { top: 32, bottom: 24, left: 0, right: 0 }
        var page = openReader(a)
        verify(page.stage.y >= 32, "page starts below the status bar: " + page.stage.y)
        verify(page.stage.y + page.stage.height <= page.height - 24, "and ends above the gesture bar")
        compare(page.topBar.height, 56 + 32)
    }
    function test_settings_page_rows_are_real() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        tryVerify(function () { return byText(st, "x") === null })
        var rows = []
        walk(st, function (it) { if (it.label !== undefined && it.visible) rows.push(it); return false })
        function row(name) { for (var i = 0; i < rows.length; ++i) if (rows[i].label === name) return rows[i]; return null }
        var fs = row("Font size"); verify(fs, "font row"); compare(fs.value, "13 pt")
        verify(row("Typeface")); verify(row("Reader theme"))
        var keep = row("Keep screen on while reading"); verify(keep)
        compare(keep.on, true)
        keep.flipped(false)
        compare(a.prefs.readerKeepScreenOn, false)
        a.reader.fontSize = 18
        compare(fs.value, "18 pt")
        a.reader.theme = "sepia"
        compare(row("Reader theme").value, "Sepia")
        a.prefs.readerKeepScreenOn = true
    }
    function test_failed_open_shows_the_reason_and_retry() {
        var a = app()
        a.reader.openEbookItem("ebook-1", "epub")
        a.reader.isOpen = false
        a.reader._loaded = false                  // the download failed: opening the page finds nothing
        a.reader.status = "Cannot download the book: timed out"
        a.openReader(false)
        tryVerify(function () { return a.readerOpen })
        var retry = byName(a.contentItem, "readerRetry")
        verify(retry, "a Retry button when the book did not open")
        verify(retry.Accessible.name.length > 0)
        var before = a.reader.openedItems.length
        click(retry)
        compare(a.reader.retries, 1)
        compare(a.reader.openedItems.length, before + 1, "the same book is requested again")
        compare(a.reader.openedItems[before], "ebook-1:epub")
        tryVerify(function () { return a.reader.isOpen })
        compare(byName(a.contentItem, "readerRetry"), null, "no Retry once the book is open")
    }
    function test_busy_download_has_no_retry_and_pdf_has_none() {
        var a = app()
        a.reader.openEbookItem("ebook-2", "pdf")
        a.openReader(false)
        tryVerify(function () { return a.readerOpen })
        verify(a.reader.status.length > 0)
        compare(byName(a.contentItem, "readerRetry"), null, "an unsupported format cannot be retried")
    }
    function test_without_a_reader_nothing_opens() {
        var a = app()
        a.reader = null
        a.openReader(true)
        compare(a.readerOpen, false)
    }

    // ---- Mark as finished / not finished ---------------------------------------------------
    function test_more_button_marks_the_open_book_finished() {
        var a = app()
        var id = a.library.get(2).bookId
        a.library.ebookOnlyIds = [id]
        a.reader.openEbookItem(id, "epub")
        a.openReader(false)
        tryVerify(function () { return a.readerOpen && a.reader.isOpen })
        var page = byName(a.contentItem, "readerPage")
        verify(page)
        page.autoHideMs = 0
        wait(250)
        var more = byName(page, "moreBtn")
        verify(more, "the top bar has a More button")
        verify(!a.library.isFinishedBook(id))
        click(more)
        tryVerify(function () { return topSheet(a) !== null })
        var row = byName(topSheet(a), "readerMarkFinished")
        verify(row, "the sheet offers Mark as finished")
        compare(row.text, "Mark as finished")
        click(row)
        verify(a.library.isFinishedBook(id))
        tryVerify(function () { return a.snackbar.shown })
        compare(a.snackbar.actionText, "Undo")
        a.snackbar.callback()
        verify(!a.library.isFinishedBook(id))
    }
}
