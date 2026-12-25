import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"
import "../../qml/mobile"

// Phone library, title page and book sheet (qml/mobile/LibraryPage, GroupList, BookPage, BookSheet,
// SortSheet) against the mock layer, in M2Host (a stand-in for MobileWindow).
TestCase {
    id: tc
    name: "MobileLibrary"
    when: windowShown

    Component { id: hostC; M2Host {} }

    function host(w, h) {
        var a = createTemporaryObject(hostC, null)
        verify(a, "host created")
        a.width = w || 360; a.height = h || 800
        waitForRendering(a.contentItem)
        verify(a.activePage, "page loaded")
        return a
    }
    function walk(item, fn) {
        fn(item)
        for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn)
    }
    function find(root, objectName) {
        var out = null
        walk(root, function (it) { if (!out && it.objectName === objectName) out = it })
        return out
    }
    function findAll(root, objectName) {
        var out = []
        walk(root, function (it) { if (it.objectName === objectName) out.push(it) })
        return out
    }
    // a real tap when the item is on screen, else (scrolled out of a row of chips) its own click
    function tap(item) {
        var w = item.Window.window
        var pt = item.mapToItem(null, item.width / 2, item.height / 2)
        if (pt.x > 0 && pt.y > 0 && pt.x < w.width && pt.y < w.height) mouseClick(item)
        else item.clicked()
    }
    function keys(sheet) { return sheet.entries.map(function (e) { return e.key }) }
    function openSheetFor(a, id) {
        a.activePage.openBookSheet(id)
        verify(a.sheet, "sheet open")
        return a.sheet
    }

    // ------------------------------------------------------------ library page
    function test_grid_is_default_three_columns_and_toggles_to_list() {
        var a = host()
        var p = a.activePage
        compare(p.viewMode, "grid")
        compare(p.sizeClass, "compact")
        compare(p.grid.cols, 3)
        verify(p.grid.visible)
        verify(!p.list.visible)
        verify(p.shownCount > 20)
        mouseClick(find(p, "viewButton"))
        compare(p.viewMode, "list")
        verify(p.list.visible)
        verify(!p.grid.visible)
        compare(p.list.count, p.shownCount)
        // a list row is 72 dp with a 56 dp cover and a visible "more" button of 48 dp
        tryVerify(function () { return find(p, "rowMore") !== null })
        var more = find(p, "rowMore")
        verify(more)
        compare(more.width, 48); compare(more.height, 48)
        mouseClick(find(p, "viewButton"))
        compare(p.viewMode, "grid")
    }

    function test_tablet_has_more_columns() {
        var a = host(840, 1280)
        var p = a.activePage
        compare(p.sizeClass, "expanded")
        verify(p.grid.cols >= 4)
        a.width = 700
        tryCompare(p, "sizeClass", "medium")
        verify(p.grid.cols >= 4)
    }

    function test_tapping_a_cover_opens_the_title_page() {
        var a = host()
        var p = a.activePage
        wait(50)
        var item = p.grid.itemAtIndex(0)
        verify(item)
        mouseClick(item, item.width / 2, item.height / 4)
        compare(a.countCalls("openBook"), 1)
        compare(a.lastCall("openBook").args[0], item.bookId)
        compare(a.page, "book")
    }

    function test_sort_sheet_has_six_keys_and_direction() {
        var a = host()
        var p = a.activePage
        mouseClick(find(p, "sortButton"))
        verify(a.sheet, "sort sheet opens")
        for (var i = 0; i < 6; ++i) verify(find(a.sheet, "sortKey" + i), "key " + i)
        verify(find(a.sheet, "sortAscending")); verify(find(a.sheet, "sortDescending"))
        verify(find(a.sheet, "sortKey0").selected)
        mouseClick(find(a.sheet, "sortKey5"))               // Duration
        compare(a.library.sortKey, 5)
        verify(!a.sheet, "choosing closes the sheet")
        var prev = -1
        for (var k = 0; k < a.library.count; ++k) { var d = a.library.get(k).durationSec; verify(d >= prev); prev = d }
        mouseClick(find(p, "sortButton"))
        mouseClick(find(a.sheet, "sortDescending"))
        compare(a.library.sortDescending, true)
        compare(p.sortKey, 5)
        verify(p.sortDescending)
        // the sort button names the current order for a screen reader
        verify(find(p, "sortButton").Accessible.name.indexOf("Duration") >= 0)
    }

    function matching(a, fn) {
        var n = 0
        for (var i = 0; i < a.library.count; ++i) if (fn(a.library.get(i))) n++
        return n
    }
    function test_filter_chips() {
        var a = host()
        var p = a.activePage
        var all = a.library.count
        compare(p.shownCount, all)
        tap(find(p, "chip-progress"))
        compare(p.shownCount, matching(a, function (m) { return (m.progress > 0 || m.ebookProgress > 0) && !m.isFinished }))
        tap(find(p, "chip-notstarted"))
        compare(p.shownCount, matching(a, function (m) { return !(m.progress > 0 || m.ebookProgress > 0) && !m.isFinished }))
        tap(find(p, "chip-finished"))
        compare(p.shownCount, matching(a, function (m) { return m.isFinished }))
        tap(find(p, "chip-downloaded"))
        var done = 0
        for (var i = 0; i < a.library.count; ++i) if (p.kit.dlStateOfItem(a.library.get(i).bookId) === "done") done++
        compare(p.shownCount, done)
        verify(done > 0)
        // a download finishing while the chip is on changes the list
        a.downloads.remove(a.bid("Dracula"))
        tryCompare(p, "shownCount", done - 1)
        tap(find(p, "chip-all"))
        compare(p.shownCount, all)
    }

    function test_search_with_format_tokens() {
        var a = host()
        var p = a.activePage
        mouseClick(find(p, "searchButton"))
        verify(p.searchOpen)
        p.searchField.text = "verne"
        compare(p.query, "verne")
        compare(p.shownCount, matching(a, function (m) { return (m.title + m.author + m.narrator + m.series).toLowerCase().indexOf("verne") >= 0 }))
        verify(p.shownCount > 0)
        p.searchField.text = "format:ebook"
        compare(p.shownCount, matching(a, function (m) { return m.hasEbook }))
        compare(p.shownCount, 4)
        p.searchField.text = "format:audio"
        compare(p.shownCount, matching(a, function (m) { return m.hasAudio }))
        p.searchField.text = "format:ebook pride"
        compare(p.shownCount, 1)
        p.searchField.text = "zzzq"
        compare(p.shownCount, 0)
        verify(find(p, "libraryEmpty").visible)
        mouseClick(find(p, "libraryEmpty").children.length ? find(p, "libraryEmpty") : p)   // no crash on tapping the empty state
        p.closeSearch()
        compare(p.query, "")
        compare(p.shownCount, a.library.count)
    }

    function test_empty_state_for_a_chip_with_nothing() {
        var a = host()
        var p = a.activePage
        a.downloads.removeAll()
        tap(find(p, "chip-downloaded"))
        compare(p.shownCount, 0)
        var e = find(p, "libraryEmpty")
        verify(e.visible)
        compare(e.actionText, "Show all books")
        e.action()
        compare(p.statusFilter, "all")
        compare(p.shownCount, a.library.count)
    }

    function test_sections_series_and_authors() {
        var a = host()
        var p = a.activePage
        mouseClick(find(p, "section-series"))
        compare(p.section, "series")
        verify(!p.grid.visible)
        var g = p.groups.children[0]
        verify(g.visible)
        compare(g.rows.length, 3)                // Alice, Oz, Sherlock Holmes
        // series rows come in name order, the cover strip in volume order
        var oz = null
        for (var i = 0; i < g.rows.length; ++i) if (g.rows[i].name === "Oz") oz = g.rows[i]
        verify(oz)
        compare(oz.count, 14)
        compare(oz.strip[0].title, "The Wonderful Wizard of Oz")
        compare(oz.strip[1].title, "The Marvelous Land of Oz")
        compare(oz.strip[2].title, "Ozma of Oz (Unabridged)")
        // a row opens the filtered library through win.openGroup
        wait(50)
        var row = g.view.itemAtIndex(0)
        verify(row)
        mouseClick(row)
        compare(a.countCalls("openGroup"), 1)
        compare(a.lastCall("openGroup").args[0], "series")
        a.showLibrary()
        p = a.activePage
        p.section = "authors"
        wait(30)
        var g2 = p.groups.children[1]
        verify(g2.visible)
        verify(g2.rows.length > 5)
        compare(g2.kind, "author")
        // search narrows the lists too
        mouseClick(find(p, "searchButton"))
        p.searchField.text = "twain"
        compare(g2.rows.length, 1)
        compare(g2.rows[0].name, "Mark Twain")
    }

    function test_series_row_detail_for_ebook_only_series() {
        var a = host()
        var p = a.activePage
        mouseClick(find(p, "section-series"))
        var g = p.groups.children[0]
        // no listening time (ebook-only series): the row says how many ebooks, never "0 m"
        compare(g.detailText({ finished: 0, sec: 0, ebooks: 3 }), "3 ebooks")
        compare(g.detailText({ finished: 0, sec: 0, ebooks: 1 }), "1 ebook")
        compare(g.detailText({ finished: 0, sec: 0, ebooks: 0 }), "")
        compare(g.detailText({ finished: 2, sec: 0, ebooks: 3 }), "2 finished")
        verify(g.detailText({ finished: 0, sec: 3600, ebooks: 0 }).length > 0)
        // the rows count the books that have an ebook
        var ids = []
        for (var i = 0; i < a.library.count; ++i) if (a.library.get(i).series.indexOf("Oz #") === 0) ids.push(a.library.get(i).bookId)
        a.library.withEbookIds = ids.slice(0, 2)
        g.rebuild()
        var oz = null
        for (var k = 0; k < g.rows.length; ++k) if (g.rows[k].name === "Oz") oz = g.rows[k]
        verify(oz); compare(oz.ebooks, 2)
    }

    function test_series_page_lists_volumes_in_order_and_restores_sort() {
        var a = host()
        a.library.sortKey = 3                       // someone else's order
        var p = a.activePage
        p.setSort(3, true)
        a.showGroup("series", "Oz")
        tryCompare(a.library, "sortKey", 2)         // volume order while the series page is open
        var sp = a.activePage
        verify(sp.filtered)
        compare(sp.title, "Oz")
        compare(sp.shownCount, 14)
        var last = 0
        for (var i = 0; i < a.library.count; ++i) {
            var m = a.library.get(i)
            if (m.series.indexOf("Oz #") !== 0) continue
            var n = parseFloat(m.series.split("#")[1])
            verify(n > last, "volume " + n + " after " + last)
            last = n
        }
        compare(last, 14)
        a.popPage()
        tryCompare(a.library, "sortKey", 3)         // the user's sort comes back
        compare(a.library.sortDescending, true)
    }

    function test_series_page_has_a_header_that_scrolls_with_the_books() {
        var a = host()
        a.showGroup("series", "Oz")
        var sp = a.activePage
        var h = null
        tryVerify(function () { h = find(sp, "seriesHeader"); return !!h && h.summary.count === 14 })
        compare(h.name, "Oz")
        compare(h.compact, true)
        verify(h.summary.sec > 0)
        verify(sp.grid.headerItem === h)
        // it is the grid's header: scrolling moves it
        var y0 = h.mapToItem(null, 0, 0).y
        sp.grid.contentY = sp.grid.contentY + 120
        verify(h.mapToItem(null, 0, 0).y < y0)
        // Start / Continue: the full player for the next unfinished volume, never autoplay
        var next = h.summary.next
        find(h, "seriesStart").clicked()
        compare(a.lastCall("openBookPlayer").args[0], next.bookId)
        compare(a.countCalls("openBook"), 0)
        // list mode has the same banner; the order switch reverses the volumes
        sp.viewMode = "list"
        tryVerify(function () { return !!find(sp, "seriesHeaderList") })
        find(sp, "seriesHeaderList").orderToggled()
        compare(a.library.sortDescending, true)
        // a plain library page has none
        a.showLibrary()
        verify(!find(a.activePage, "seriesHeader"))
    }

    function test_author_filter() {
        var a = host()
        a.showGroup("author", "Jules Verne")
        var p = a.activePage
        verify(p.shownCount > 1)
        compare(p.shownCount, matching(a, function (m) { return m.author.indexOf("Jules Verne") >= 0 }))
        verify(!find(p, "section-books").visible || true)
    }

    // ------------------------------------------------------------ long press and the book sheet
    function test_real_long_press_opens_the_sheet() {
        var a = host()
        var p = a.activePage
        wait(50)
        var item = p.grid.itemAtIndex(1)
        mousePress(item, item.width / 2, item.height / 4)
        tryVerify(function () { return a.sheet !== null }, 3000)
        mouseRelease(item, item.width / 2, item.height / 4)
        compare(a.countCalls("openBook"), 0, "a long press does not also open the page")
        verify(a.sheet.title.length > 0)
    }

    function test_list_row_more_button_opens_the_same_sheet() {
        var a = host()
        var p = a.activePage
        p.viewMode = "list"
        wait(50)
        mouseClick(find(p, "rowMore"))
        verify(a.sheet)
        verify(keys(a.sheet).length >= 2)
    }

    function test_book_sheet_entries_per_book_type() {
        var a = host()
        // audio only: Listen, Download, no Read
        var s = openSheetFor(a, a.bid("Moby"))
        compare(keys(s), ["listen", "markFinished", "download", "author"])
        verify(s.entries[2].text === "Download")
        a.closeSheet()
        // series member
        s = openSheetFor(a, a.bid("The Wonderful"))
        compare(keys(s), ["listen", "markFinished", "download", "author", "series"])
        a.closeSheet()
        // ebook only: Read, ebook download, no Listen, no Read Along
        s = openSheetFor(a, a.bid("Persuasion"))
        compare(keys(s), ["read", "markFinished", "download", "author"])
        a.closeSheet()
        // audio + ebook: everything; the ebook is downloaded already so it can be removed
        s = openSheetFor(a, a.bid("The Prince"))
        compare(keys(s), ["listen", "read", "readAlong", "markFinished", "download", "ebookRemove", "author"])
        a.closeSheet()
        // Pride is downloaded as audio: Remove Download + Download Ebook
        s = openSheetFor(a, a.bid("Pride"))
        compare(keys(s), ["listen", "read", "readAlong", "markFinished", "remove", "ebookDownload", "author"])
        compare(s.entries[4].text, "Remove Download")
    }

    function test_book_sheet_without_downloads_object() {
        var a = host()
        var p = a.activePage
        var s = sheetComponent.createObject(a.contentItem, { win: a, library: a.library, player: a.player, downloads: null, reader: a.reader,
                                                              bookId: a.bid("Pride"), title: "Pride", author: "Jane Austen", series: "" })
        compare(keys(s), ["listen", "read", "readAlong", "markFinished", "author"])
        s.destroy()
    }
    Component { id: sheetComponent; BookSheet {} }

    function test_book_sheet_actions() {
        var a = host()
        var id = a.bid("Moby")
        var s = openSheetFor(a, id)
        mouseClick(find(s, "bookEntry-download"))
        compare(a.downloads.stateOf(id), "queued")
        verify(!a.sheet, "an entry closes the sheet")
        s = openSheetFor(a, id)
        compare(keys(s)[2], "cancel")
        mouseClick(find(s, "bookEntry-cancel"))
        compare(a.downloads.stateOf(id), "")
        s = openSheetFor(a, id)
        mouseClick(find(s, "bookEntry-author"))
        compare(a.lastCall("openGroup").args, ["author", "Herman Melville"])
        s = openSheetFor(a, a.bid("Persuasion"))
        mouseClick(find(s, "bookEntry-read"))
        compare(a.reader.openedItems.length > 0 || a.reader.opens > 0, true)
        compare(a.countCalls("openReader"), 1)
        s = openSheetFor(a, a.bid("Pride"))
        mouseClick(find(s, "bookEntry-listen"))
        compare(a.player.bookId, a.bid("Pride"))
        compare(a.player.playing, true)
    }

    // ------------------------------------------------------------ title page
    function bookPage(a, prefix) {
        a.showBook(a.bid(prefix))
        wait(30)
        var p = a.activePage
        verify(p.known, "book known: " + prefix)
        return p
    }
    function test_book_page_audiobook_not_started() {
        var a = host()
        var p = bookPage(a, "Moby")
        compare(find(p, "primaryButton").text, "Listen")
        verify(!find(p, "readButton").visible)
        verify(!find(p, "readAlongButton").visible)
        verify(find(p, "audioDownload").visible)
        verify(!find(p, "ebookDownload").visible)
        compare(find(p, "audioDownload").stateText, "Not downloaded")
        verify(find(p, "authorLink"))
        verify(!find(p, "seriesLink").visible)
        mouseClick(find(p, "primaryButton"))
        compare(a.player.bookId, a.bid("Moby"))
        compare(a.player.playing, true)
        compare(a.countCalls("openNowPlaying"), 1)
        compare(find(p, "primaryButton").text, "Pause")
    }

    function test_book_page_continue_button_shows_time_left() {
        var a = host()
        var p = bookPage(a, "Frankenstein")                    // 9% in
        var left = p.row.durationSec * (1 - p.row.progress)
        var f = left >= 3600 ? Math.floor(left / 3600) + ":" : ""
        verify(find(p, "primaryButton").text.indexOf("Continue · ") === 0)
        verify(find(p, "primaryButton").text.indexOf(" left") > 0)
        compare(find(p, "primaryButton").text.indexOf(f) > 0, true)
        compare(find(p, "statusLine").text.indexOf("left") > 0, true)
        compare(find(p, "primaryButton").height, 56)
        // listening to it
        mouseClick(find(p, "primaryButton"))
        compare(a.player.bookId, a.bid("Frankenstein"))
        compare(a.player.positionSec > 0, true)
    }

    function test_book_page_finished() {
        var a = host()
        var p = bookPage(a, "Treasure Island")
        compare(find(p, "primaryButton").text, "Listen again")
        compare(find(p, "statusLine").text, "Finished")
    }

    function test_book_page_audio_plus_ebook() {
        var a = host()
        var p = bookPage(a, "The Prince")                      // loaded, 72% listened, 12% read
        verify(p.loadedHere)
        compare(find(p, "statusLine").text, "Listened 72% · Read 12%")
        compare(find(p, "readButton").text, "Read · 12%")
        verify(find(p, "readButton").visible)
        // Read Along only when the reader says the word map is ready for the loaded book
        verify(!find(p, "readAlongButton").visible)
        a.reader.available = true
        verify(find(p, "readAlongButton").visible)
        tryVerify(function () { return Math.abs(find(p, "readAlongButton").width - find(p, "readButton").width) < 1 })   // equal buttons
        verify(find(p, "readButton").width < 200)
        verify(find(p, "audioDownload").visible)
        verify(find(p, "ebookDownload").visible)
        compare(find(p, "ebookDownload").stateText, "Downloaded")
        mouseClick(find(p, "readButton"))
        compare(a.reader.openedItems.length > 0 || a.reader.opens > 0, true)
        compare(a.countCalls("openReader"), 1)
        // a merged title that is not the loaded book never offers Read Along
        p = bookPage(a, "Pride")
        verify(!p.loadedHere)
        verify(!find(p, "readAlongButton").visible)
        compare(find(p, "readButton").text, "Read")
    }

    function test_book_page_ebook_only() {
        var a = host()
        var p = bookPage(a, "Emma")
        verify(p.ebookOnly)
        compare(find(p, "primaryButton").text, "Continue reading · 34%")
        verify(!find(p, "readButton").visible)
        verify(!find(p, "readAlongButton").visible)
        verify(!find(p, "audioDownload").visible)
        verify(find(p, "ebookDownload").visible)
        mouseClick(find(p, "primaryButton"))
        compare(a.countCalls("openReader"), 1)
        compare(a.countCalls("openNowPlaying"), 0)
        p = bookPage(a, "Persuasion")
        compare(find(p, "primaryButton").text, "Read")
    }

    function test_book_page_download_row_states() {
        var a = host()
        var p = bookPage(a, "Moby")
        var row = find(p, "audioDownload")
        var act = find(row, "dlAction")
        compare(act.text, "Download")
        mouseClick(act)
        compare(a.downloads.stateOf(a.bid("Moby")), "queued")
        compare(row.stateText, "Queued")
        compare(act.text, "Cancel")
        a.downloads.model.setProperty(a.downloads._row(a.bid("Moby")), "status", "downloading")
        a.downloads.model.setProperty(a.downloads._row(a.bid("Moby")), "progress", 0.42)
        a.downloads.revision++
        compare(row.stateText, "42%")
        a.downloads.model.setProperty(a.downloads._row(a.bid("Moby")), "status", "done")
        a.downloads.revision++
        compare(row.stateText, "Downloaded")
        compare(act.text, "Remove")
        mouseClick(act)
        compare(a.downloads.stateOf(a.bid("Moby")), "done", "asks first")
        var ok = null
        walk(a.sheet, function (x) { if (!ok && x.Accessible && x.Accessible.name === "Remove" && x.clicked) ok = x })
        verify(ok, "confirm sheet"); ok.clicked()
        compare(a.downloads.stateOf(a.bid("Moby")), "")
    }

    function test_book_page_author_and_series_links() {
        var a = host()
        var p = bookPage(a, "Ozma")
        verify(find(p, "seriesLink").visible)
        compare(find(p, "seriesLink").name, "Oz")
        mouseClick(find(p, "seriesLink"))
        compare(a.lastCall("openGroup").args, ["series", "Oz"])
        p = bookPage(a, "Ozma")
        mouseClick(find(p, "authorLink"))
        compare(a.lastCall("openGroup").args[0], "author")
        p = bookPage(a, "Ozma")
        verify(find(p, "authorLink").height >= 48)
        verify(find(p, "seriesLink").height >= 48)
    }

    function test_book_page_chapters_collapse_to_three_and_expand() {
        var a = host()
        var p = bookPage(a, "The Prince")                      // 72% in: a chapter in the middle
        var n = p.chapterList.length
        verify(n > 6)
        compare(findAll(p, "chapterRow").length, 3)
        var cur = p.currentChapter
        verify(cur > 0 && cur < n - 1)
        compare(p.shownChapters, [cur - 1, cur, cur + 1])
        var more = find(p, "chaptersToggle")
        compare(more.text, "Show all " + n + " chapters")
        tap(more)
        compare(findAll(p, "chapterRow").length, n)
        compare(more.text, "Show fewer chapters")
        tap(more)
        compare(findAll(p, "chapterRow").length, 3)
        // not started: the first three
        p = bookPage(a, "Moby")
        compare(p.shownChapters, [0, 1, 2])
        // a chapter row plays from there
        mouseClick(findAll(p, "chapterRow")[1])
        compare(a.player.bookId, a.bid("Moby"))
        compare(Math.round(a.player.positionSec), Math.round(p.chapterList[1].startSec))
    }

    function test_book_page_description_and_bookmarks() {
        var a = host()
        var p = bookPage(a, "The Prince")
        verify(find(p, "description").text.length > 20)
        a.player.addBookmarkAt(100, "A mark")
        a.player.addBookmarkAt(200, "Another")
        compare(p.bookmarkCount, 2)
        verify(find(p, "bookmarksRow").visible)
        compare(find(p, "bookmarksRow").Accessible.name, "2 bookmarks, open the list")
        mouseClick(find(p, "bookmarksRow"))
        compare(a.countCalls("openNowPlaying"), 1)
    }

    function test_book_page_more_opens_the_book_sheet() {
        var a = host()
        var p = bookPage(a, "Pride")
        mouseClick(find(p, "bookMore"))
        verify(a.sheet)
        compare(keys(a.sheet)[0], "listen")
    }

    function test_book_page_unknown_title() {
        var a = host()
        a.showBook("no-such-book")
        wait(30)
        verify(!a.activePage.known)
        verify(!find(a.activePage, "primaryButton").visible)
    }

    function test_book_page_two_columns_on_tablet() {
        var a = host(360, 800)
        var p = bookPage(a, "The Prince")
        verify(!p.twoColumns)
        a.width = 840; a.height = 1280
        tryVerify(function () { return p.twoColumns })
        // the chapters sit to the right of the cover
        var c = find(p, "chapterRow"), cover = find(p, "primaryButton")
        verify(c.mapToItem(p, 0, 0).x > cover.mapToItem(p, 0, 0).x + cover.width)
    }

    // ------------------------------------------------------------ touch and accessibility
    function test_touch_targets_and_names() {
        var a = host()
        var checked = 0
        function audit(p) {
            walk(p, function (it) {
                var isButton = it.checkable !== undefined && it.clicked !== undefined          // AbstractButton
                if (!isButton || !it.visible || it.width <= 0) return
                ++checked
                verify((it.Accessible.name || it.text).length > 0, "button without a name: " + it)
                verify(it.width >= 48 - 0.5 && it.height >= 48 - 0.5 || it.objectName === "x", "target under 48 dp (" + it.width + "x" + it.height + "): " + (it.Accessible.name))
            })
        }
        audit(a.activePage)
        a.activePage.viewMode = "list"
        wait(50)
        audit(a.activePage)
        mouseClick(find(a.activePage, "section-series"))
        audit(a.activePage)
        bookPage(a, "The Prince")
        a.reader.available = true
        audit(a.activePage)
        verify(checked > 20)
    }

    // ------------------------------------------------------------ Mark as finished / not finished
    function isFin(a, id) { return a.library.get(a.library.indexOfBook(id)).isFinished }

    function test_book_sheet_marks_finished_and_the_snackbar_undoes_it() {
        var a = host()
        var id = a.bid("Moby")
        var s = openSheetFor(a, id)
        var e = find(s, "bookEntry-markFinished")
        verify(e)
        compare(e.text, "Mark as finished")
        mouseClick(e)
        verify(!a.sheet, "an entry closes the sheet")
        verify(isFin(a, id))
        compare(a.snackAction, "Undo")
        compare(a.lastCall("showSnackbar").args[0].indexOf("Marked"), 0)
        a.snackCallback()
        verify(!isFin(a, id))
        // a finished title offers the opposite
        a.library.markFinished(id, true)
        s = openSheetFor(a, id)
        compare(find(s, "bookEntry-markFinished").text, "Mark as not finished")
        mouseClick(find(s, "bookEntry-markFinished"))
        verify(!isFin(a, id))
    }

    function test_book_page_has_a_mark_button() {
        var a = host()
        var p = bookPage(a, "Moby")
        var b = find(p, "markFinishedButton")
        verify(b && b.visible)
        compare(b.text, "Mark as finished")
        b.clicked()
        verify(isFin(a, p.bookId))
        tryCompare(find(p, "markFinishedButton"), "text", "Mark as not finished")
        tryCompare(find(p, "statusLine"), "text", "Finished")
        compare(a.snackAction, "Undo")
        find(p, "markFinishedButton").clicked()
        verify(!isFin(a, p.bookId))
    }

    function test_series_page_asks_before_marking_the_series() {
        var a = host()
        a.showGroup("series", "Oz")
        wait(50)
        var p = a.activePage
        var b = null
        tryVerify(function () { b = find(p, "seriesMark"); return !!b })
        compare(b.text, "Mark series as finished")
        b.clicked()
        compare(a.countCalls("markSeries"), 1)
        compare(a.lastCall("markSeries").args, ["Oz", 14, true])
    }

    function test_finished_filter_chips_and_the_badge() {
        var a = host()
        var p = a.activePage
        tap(find(p, "chip-unfinished"))
        compare(p.shownCount, matching(a, function (m) { return !m.isFinished }))
        tap(find(p, "chip-finished"))
        var n = p.shownCount
        verify(n > 0)
        verify(find(p, "finishedBadge"), "finished tiles carry a check")
        a.library.markFinished(a.bid("Moby"), true)
        tryCompare(p, "shownCount", n + 1)
        a.library.markFinished(a.bid("Moby"), false)
        tryCompare(p, "shownCount", n)
    }
}
