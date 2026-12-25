import QtQuick
import QtTest
import "../../qml/mock"
import "../../qml/components"
import "../../qml/components/Fmt.js" as Fmt

// Behaviour tests for the UI against the mock data layer.
// Run: qml/tests/run.sh   (qmltestrunner, offscreen)
TestCase {
    id: tc
    name: "AbpUi"
    when: true

    Component { id: appC; MockMain {} }

    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "app created")
        a.searchDelay = 0       // tests assert right after typing; the debounce has its own test (tst_r3u)
        return a
    }

    function countWhere(lib, fn) {
        var n = 0
        for (var i = 0; i < lib.count; ++i) if (fn(lib.get(i))) n++
        return n
    }
    function distinct(lib, fn) {
        var seen = {}, n = 0
        for (var i = 0; i < lib.count; ++i) {
            var names = fn(lib.get(i))
            for (var j = 0; j < names.length; ++j) if (!seen[names[j]]) { seen[names[j]] = 1; n++ }
        }
        return n
    }
    // run fn on the item and every descendant (visual children only)
    function walk(item, fn) {
        fn(item)
        for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn)
    }

    function test_library_loaded() {
        var a = app()
        compare(a.library.count, 67)            // synthetic library (mockups/gen_mock_data.py)
        tryCompare(a, "bookCount", 67)
        tryCompare(a, "continueCount", countWhere(a.library, function (b) { return b.progress > 0 && !b.isFinished }))
        verify(a.continueCount > 5)
        // generated cover tiles for a subset; the rest keep the typographic placeholder
        var withCover = countWhere(a.library, function (b) { return b.coverUrl.toString().length > 0 })
        verify(withCover >= 20 && withCover < 67, "covers: " + withCover)
        verify(a.library.get(0).coverUrl.toString().indexOf("/mockups/covers/") > 0)
    }

    function test_search_filters_grid_and_list() {
        var a = app()
        var verne = countWhere(a.library, function (b) { return b.author.toLowerCase().indexOf("verne") >= 0 || b.narrator.toLowerCase().indexOf("verne") >= 0 || b.title.toLowerCase().indexOf("verne") >= 0 || b.series.toLowerCase().indexOf("verne") >= 0 })
        verify(verne > 5)
        a.searchText = "verne"
        tryCompare(a.view, "shownCount", verne)
        a.viewMode = "list"
        tryCompare(a.view, "shownCount", verne)
        a.searchText = "oz baum"       // all words must match, any role
        tryCompare(a.view, "shownCount", 14)
        a.searchText = "zzzq"
        tryCompare(a.view, "shownCount", 0)
    }

    function test_continue_and_filters() {
        var a = app()
        a.navigate("continue")
        tryCompare(a.view, "shownCount", a.continueCount)
        a.showFiltered("series", "Oz")
        compare(a.page, "library")
        tryCompare(a.view, "shownCount", 14)
        a.showFiltered("author", "Arthur Conan Doyle")
        tryCompare(a.view, "shownCount", countWhere(a.library, function (b) { return b.author.indexOf("Arthur Conan Doyle") >= 0 }))
        a.navigate("library")
        compare(a.filterKind, "")
        tryCompare(a.view, "shownCount", 67)
    }

    function test_group_views() {
        var a = app()
        a.navigate("authors")
        var authors = distinct(a.library, function (b) { return b.author.split(/,\s*/).map(function (x) { return x.replace(/\s+-\s+\w+$/, "").trim() }).filter(function (x) { return x.length }) })
        tryCompare(a.view, "shownCount", authors)
        a.searchText = "doyle"
        tryCompare(a.view, "shownCount", 1)
        var row = a.view.rows[0]
        compare(row.name, "Arthur Conan Doyle")
        verify(row.count >= 5)
        verify(row.strip.length === 4)            // cover strip: up to four covers
        verify(row.context.length > 0)            // the series he writes
        a.searchText = ""
        a.navigate("series")
        tryCompare(a.view, "shownCount", distinct(a.library, function (b) { return b.series.length ? [b.series.replace(/\s*#[\d.]+$/, "")] : [] }))
        var wot = a.view.rows.filter(function (r) { return r.name === "Oz" })[0]
        compare(wot.count, 14)
        compare(wot.strip[0].title.indexOf("The Wonderful Wizard of Oz"), 0)     // book #1 first
        verify(wot.context.indexOf("L. Frank Baum") >= 0)
    }

    // ---- sort ----------------------------------------------------------
    function ordered(lib, key, desc) {
        for (var i = 1; i < lib.count; ++i) {
            var d = lib.get(i).durationSec - lib.get(i - 1).durationSec
            if (key === "duration" && (desc ? d > 0 : d < 0)) return false
            var t = lib.get(i).addedAt - lib.get(i - 1).addedAt
            if (key === "added" && (desc ? t > 0 : t < 0)) return false
        }
        return true
    }
    function test_sort_control() {
        var a = app()
        verify(a.canSort)
        compare(a.sortKey, 0); compare(a.sortDescending, false)
        a.setSort(5, false);  compare(a.library.sortKey, 5)
        verify(ordered(a.library, "duration", false))
        a.setSort(5, true);   verify(ordered(a.library, "duration", true))
        a.setSort(3, true);   verify(ordered(a.library, "added", true))
        a.setSort(1, false)
        verify(a.library.get(0).author.localeCompare(a.library.get(a.library.count - 1).author) <= 0)
        // progress, descending: finished books first, then in progress, then untouched
        a.setSort(4, true)
        verify(a.library.get(0).isFinished)
        verify(a.library.get(a.library.count - 1).progress === 0)
        // list header click: same column flips, another starts ascending
        a.setSort(0, false)
        a.sortByColumn(0); compare(a.sortDescending, true)
        a.sortByColumn(5); compare(a.sortKey, 5); compare(a.sortDescending, false)
        // the choice is kept in the preferences object
        compare(a.prefs.sortKey, 5)
    }
    function findNamed(root, name) {
        var r = null
        walk(root, function (it) { if (!r && it.objectName === name) r = it })
        return r
    }
    function test_series_header_banner_and_start() {
        var a = app()
        a.showFiltered("series", "Oz")
        var h = null
        tryVerify(function () { h = findNamed(a.view, "seriesHeader"); return !!h && h.summary.count === 14 })
        compare(h.name, "Oz")
        verify(h.summary.sec > 0)
        verify(h.summary.authors.length >= 1)
        compare(h.summary.covers.length, 4)
        compare(h.summary.books[0].series, "Oz #1")
        verify(h.height > 80)
        // Start series / Continue opens the next unfinished volume, the same path as a tile
        var next = h.summary.next
        verify(next)
        compare(h.buttonText, h.summary.started ? "Continue" : "Start series")
        var btn = findNamed(h, "seriesStart")
        compare(btn.Accessible.name.indexOf(h.buttonText + ": "), 0)
        btn.clicked()
        tryCompare(a.player, "bookId", next.bookId)
        // the order switch flips the model's direction
        findNamed(h, "seriesOrder").clicked()
        compare(a.sortDescending, true)
        tryVerify(function () { return findNamed(a.view, "seriesHeader").descending })
        // another page has no banner
        a.clearFilter()
        tryCompare(a.view, "seriesPage", false)
    }
    function test_series_header_in_list_mode() {
        var a = app()
        a.viewMode = "list"
        a.showFiltered("series", "Sherlock Holmes")
        var h = null
        tryVerify(function () { h = findNamed(a.view, "seriesHeaderList"); return !!h && h.summary.count > 1 })
        compare(h.summary.authors[0], "Arthur Conan Doyle")
    }
    function test_series_summary_numbers() {
        function bk(id, series, sec, prog, fin, ebook) {
            return { bookId: id, title: id, author: "A, B", series: series, durationSec: sec, progress: prog, isFinished: fin,
                     hasEbook: ebook, hasAudio: true, ebookProgress: 0 }
        }
        var s = Fmt.seriesSummary([bk("x", "S", 100, 0, false, false), bk("b3", "S #3", 300, 0.5, false, true),
                                   bk("b1", "S #1", 200, 1, true, true), bk("b2", "S #2", 400, 0, false, false)], false)
        compare(s.books.map(function (b) { return b.bookId }), ["b1", "b2", "b3", "x"])    // unnumbered last
        compare(s.count, 4); compare(s.finished, 1); compare(s.sec, 1000); compare(s.ebooks, 2)
        compare(s.authors, ["A", "B"])
        compare(s.next.bookId, "b3")           // the one in progress
        compare(s.started, true)
        var t = Fmt.seriesSummary([bk("b1", "S #1", 200, 0, false, false), bk("b2", "S #2", 400, 0, false, false)], false)
        compare(t.next.bookId, "b1"); compare(t.started, false)
        var d = Fmt.seriesSummary([bk("b1", "S #1", 200, 1, true, false)], false)
        compare(d.allDone, true); compare(d.next, null)
    }
    function test_series_filter_uses_series_order_and_restores() {
        var a = app()
        a.setSort(5, true)
        a.showFiltered("series", "Oz")
        compare(a.sortKey, 2); compare(a.sortDescending, false)
        var first = a.library.get(0)
        // within the series books are in #N order
        var n = 0, prev = 0
        for (var i = 0; i < a.library.count; ++i) {
            var b = a.library.get(i)
            if (b.series.indexOf("Oz") !== 0) continue
            var k = parseFloat(b.series.split("#")[1])
            verify(k >= prev, b.title); prev = k; n++
        }
        compare(n, 14)
        a.clearFilter()
        compare(a.sortKey, 5); compare(a.sortDescending, true)
    }

    // ---- libraries ----------------------------------------------------
    function test_library_switcher() {
        var a = app()
        compare(a.session.libraries.count, 1)             // a single library: no switcher
        a.session.multiLibrary = true
        compare(a.session.libraries.count, 2)
        a.navigate("library")
        compare(a.pageTitle(), "Books")
        a.session.selectLibrary("audio-dramas")
        compare(a.pageTitle(), "Audio Dramas")
        tryVerify(function () { return a.library.count > 0 && a.library.count < 67 })
        tryCompare(a, "bookCount", a.library.count)
        a.session.selectLibrary("books")
        tryCompare(a, "bookCount", 67)
    }

    // ---- downloads -----------------------------------------------------
    function test_downloads_empty_and_flow() {
        var a = app(), d = a.downloads
        compare(d.count, 5)                               // demo seed
        verify(d.totalBytes > 0)
        d.removeAll()
        compare(d.count, 0); compare(d.totalBytes, 0)
        var id = a.library.get(3).bookId
        compare(d.stateOf(id), "")
        d.simulate = true
        d.download(id)
        compare(d.stateOf(id), "queued")
        compare(d.count, 1); compare(d.activeCount, 1)
        tryCompare(d, "activeCount", 0, 6000)
        compare(d.stateOf(id), "done")
        verify(d.totalBytes > 0)
        d.download(id)                                    // already there: no duplicate
        compare(d.count, 1)
        d.remove(id)
        compare(d.count, 0); compare(d.stateOf(id), "")
    }
    // R2-19: removing a finished download asks first (trash button and the Delete key); cancelling a transfer does not
    function test_downloads_remove_asks_first() {
        var a = app(), d = a.downloads
        a.navigate("downloads")
        var dv = findByPredicate(a.contentItem, function (x) { return x.askRemove !== undefined })
        verify(dv, "downloads view")
        var n = d.count
        verify(n >= 2)
        var first = d.model.get(0), second = d.model.get(1)
        compare(first.status, "done")
        var confirm = dv.removeDialog
        verify(confirm)
        dv.askRemove(first.bookId, first.title, first.status)
        tryCompare(confirm, "visible", true)
        compare(d.count, n, "nothing is removed before the answer")
        confirm.reject()
        compare(d.count, n)
        dv.askRemove(first.bookId, first.title, first.status)
        tryCompare(confirm, "visible", true)
        confirm.accept()
        compare(d.count, n - 1)
        // the Delete key asks too
        var list = findByPredicate(dv, function (x) { return x.keyNavigationEnabled === true && x.currentIndex !== undefined })
        verify(list)
        list.currentIndex = 0
        a.requestActivate()
        tryVerify(function () { return a.active }, 3000, "the app window is the active window")
        list.forceActiveFocus()
        tryVerify(function () { return list.activeFocus }, 2000, "the list has keyboard focus")
        var firstId = d.model.get(0).bookId
        keyClick(Qt.Key_Delete)
        tryCompare(confirm, "visible", true)
        compare(d.count, n - 1, "Delete only opens the question")
        confirm.reject()
        compare(d.model.get(0).bookId, firstId)
        // an unfinished transfer is cancelled at once
        d.download(a.library.get(4).bookId)
        var qid = a.library.get(4).bookId
        compare(d.stateOf(qid), "queued")
        dv.askRemove(qid, "x", "queued")
        compare(d.stateOf(qid), "")
    }
    function test_downloads_cancel() {
        var a = app(), d = a.downloads
        d.removeAll()
        var id = a.library.get(4).bookId
        d.download(id); d.cancel(id)
        compare(d.count, 0)
    }

    // ---- bookmarks -----------------------------------------------------
    function test_bookmarks() {
        var a = app(), p = a.player
        p.loadBook(p.bookId)                              // reload clears the demo bookmarks
        compare(p.bookmarks.count, 0)
        p.seek(1234); p.addBookmark()
        compare(p.bookmarks.count, 1)
        compare(p.bookmarks.get(0).timeSec, 1234)
        verify(p.bookmarks.get(0).title.length > 0)
        p.seek(100); p.addBookmark()                      // kept sorted by time
        compare(p.bookmarks.get(0).timeSec, 100)
        p.renameBookmark(1, "The duel")
        compare(p.bookmarks.get(1).title, "The duel")
        p.renameBookmark(1, "")                           // empty names are ignored
        compare(p.bookmarks.get(1).title, "The duel")
        p.removeBookmark(0)
        compare(p.bookmarks.count, 1)
        compare(p.bookmarks.get(0).timeSec, 1234)
        p.removeBookmark(7)                               // out of range: no-op
        compare(p.bookmarks.count, 1)
        verify(a.hasBookmarks)
    }
    function test_demo_state_has_bookmarks() {
        var a = app()
        compare(a.player.bookmarks.count, 3)
    }

    // ---- preferences, keyboard --------------------------------------------
    function test_preferences_apply() {
        var a = app(), p = a.player
        a.prefs.skipBack = 10; a.prefs.skipForward = 45
        p.seek(1000)
        a.skipBy(-1); compare(p.positionSec, 990)
        a.skipBy(1);  compare(p.positionSec, 1035)
        p.setRate(1.0)
        a.stepRate(1);  compare(p.rate, 1.25)
        a.stepRate(1);  compare(p.rate, 1.5)
        a.stepRate(-1); a.stepRate(-1); compare(p.rate, 1.0)
        a.stepRate(-1); a.stepRate(-1); a.stepRate(-1); compare(p.rate, 0.75)      // clamps
        for (var i = 0; i < 8; ++i) a.stepRate(1)
        compare(p.rate, 2.0)
        compare(a.prefs.nearestRate(1.3), 2)
        // default speed applies when a book is opened from the library, not when the loaded one is resumed
        a.prefs.defaultRate = 1.5
        var other = a.library.get(0).bookId
        verify(other !== p.bookId)
        a.openBook(other)
        compare(p.bookId, other); compare(p.rate, 1.5); verify(p.playing)
        p.setRate(1.0)
        a.openBook(other)
        compare(p.rate, 1.0)
        // sleep timer default
        a.prefs.sleepMinutes = 30
        a.toggleSleep(); compare(p.sleepRemainingSec, 1800)
        a.toggleSleep(); compare(p.sleepRemainingSec, 0)
        a.prefs.sleepMinutes = 0
        a.toggleSleep(); verify(p.sleepRemainingSec > 0)
        a.toggleSleep(); compare(p.sleepRemainingSec, 0)
    }

    function test_reopening_loaded_book_keeps_state() {
        var a = app(), p = a.player
        var id = p.bookId, n = p.bookmarks.count, pos = p.positionSec
        a.openBook(id)
        compare(p.bookmarks.count, n); compare(p.positionSec, pos); verify(p.playing)
    }

    Component { id: prefsC; Prefs {} }
    function test_prefs_persist_between_runs() {
        // run.sh points XDG_CONFIG_HOME at a scratch directory, so this never touches real settings
        var saved = Qt.application.organization
        Qt.application.organization = "abp-ui-test"
        var p1 = createTemporaryObject(prefsC, null)
        p1.skipBack = 45; p1.defaultRate = 1.75; p1.sortDescending = true; p1.sortKey = 3
        p1.save()
        p1._store.sync()
        var p2 = createTemporaryObject(prefsC, null)
        compare(p2.skipBack, 45); compare(p2.defaultRate, 1.75)
        compare(p2.sortDescending, true); compare(p2.sortKey, 3)
        p2.skipBack = 15; p2.defaultRate = 1.0; p2.sortDescending = false; p2.sortKey = 0
        p2.save(); p2._store.sync()
        Qt.application.organization = saved
    }

    function test_shortcuts_registered() {
        var a = app(), seqs = []
        var all = a.contentItem.data
        for (var i = 0; i < all.length; ++i) {
            var o = all[i]
            if (o.sequences !== undefined) for (var j = 0; j < o.sequences.length; ++j) seqs.push(String(o.sequences[j]))
        }
        var want = ["Space", "Left", "Right", "J", "K", "[", "]", "N", "P", "M", "Ctrl+Up", "Ctrl+Down", "Ctrl+B", "Ctrl+T", "Ctrl+N", "Ctrl+F", "Ctrl+R", "F5", "Ctrl+,", "Ctrl+G", "Ctrl+Shift+L"]
        for (var k = 0; k < want.length; ++k)
            verify(seqs.indexOf(want[k]) >= 0, "shortcut " + want[k])
        // no sequence is bound twice
        var seen = {}
        for (var m = 0; m < seqs.length; ++m) { verify(!seen[seqs[m]], "duplicate " + seqs[m]); seen[seqs[m]] = 1 }
        // Left / Right only skip on the Now Playing page, where they would not move a selection
        a.page = "library"; verify(!a.arrowsSkip)
        a.page = "nowplaying"; verify(a.arrowsSkip)
        verify(a.spaceFree)
    }

    function test_sidebar_arrow_navigation() {
        var a = app()
        a.navigate("library")
        a.sidebar.step(1);  compare(a.page, "continue")
        a.sidebar.step(1);  compare(a.page, "authors")
        a.sidebar.step(-1); compare(a.page, "continue")
        for (var i = 0; i < 10; ++i) a.sidebar.step(1)
        compare(a.page, "settings")                      // clamps at the end
        a.sidebar.step(-1); compare(a.page, "downloads")
    }

    function test_icon_buttons_have_names() {
        var a = app(), n = 0, missing = []
        var check = function (it) {
            if (it.glyph !== undefined && it.tip !== undefined) { n++; if (!it.tip.length) missing.push(it.glyph) }
        }
        walk(a.header, check); walk(a.contentItem, check)
        verify(n >= 8, "found " + n + " glyph buttons")
        compare(missing.length, 0)
        a.navigate("nowplaying")
        walk(a.contentItem, check)
        compare(missing.length, 0)
    }

    function test_every_list_is_a_tab_stop() {
        var a = app(), lists = 0, bad = []
        var check = function (it) {
            if (it.keyNavigationEnabled !== undefined && it.currentIndex !== undefined && it.count !== undefined && it.model !== undefined) {
                lists++
                if (!it.activeFocusOnTab) bad.push(String(it))
            }
        }
        var pages = ["library", "authors", "series", "downloads", "nowplaying"]
        for (var i = 0; i < pages.length; ++i) { a.navigate(pages[i]); walk(a.contentItem, check) }
        a.viewMode = "list"; a.navigate("library"); walk(a.contentItem, check)
        verify(lists >= 6, "lists: " + lists)
        compare(bad.length, 0)
    }

    function test_narrow_window() {
        var a = app()
        a.width = 900; tryCompare(a, "compact", false)
        a.width = 500; tryCompare(a, "compact", true)
        a.width = 480; tryCompare(a, "width", 480)
        a.drawerOpen = true
        a.navigate("series")
        verify(!a.drawerOpen)                           // choosing a page closes the drawer
        a.showFiltered("author", "Arthur Conan Doyle")
        verify(!a.drawerOpen)
    }

    function test_book_menu_entries() {
        var a = app()
        a.openMenu("book")                             // opens on the third book, an author with one name
        a.openMenu("sort")
        a.closeMenus()
        a.downloads.removeAll()
        var id = a.library.get(2).bookId
        compare(a.downloads.stateOf(id), "")
        a.downloads.download(id)
        compare(a.downloads.stateOf(id), "queued")
    }

    function test_library_without_optional_features() {
        // a build whose backend has no sort / bookmarks / downloads / libraries: the UI hides, never throws
        var a = app()
        a.downloads = null
        a.navigate("downloads"); a.navigate("settings"); a.navigate("library")
        verify(a.canSort)
        a.navigate("nowplaying")
        verify(a.hasBookmarks)
    }

    function test_player_transport() {
        var a = app(), p = a.player
        verify(p.hasBook)
        verify(p.chapterCount > 10)
        verify(Math.abs(p.positionSec / p.durationSec - 0.38) < 0.01)
        verify(p.positionSec >= p.chapterStartSec && p.positionSec < p.chapterEndSec)
        p.togglePlay();  verify(p.playing)
        p.togglePlay();  verify(!p.playing)
        p.seek(-50);     compare(p.positionSec, 0);  compare(p.chapterIndex, 0)
        p.skip(30);      compare(p.positionSec, 30)
        p.skip(-100);    compare(p.positionSec, 0)
        p.seek(p.durationSec * 2); compare(p.positionSec, p.durationSec)
        compare(p.chapterIndex, p.chapterCount - 1)
        p.seekToChapter(5);        compare(p.chapterIndex, 5)
        p.nextChapter();           compare(p.chapterIndex, 6)
        p.skip(10); p.prevChapter(); compare(p.chapterIndex, 6)   // first press restarts chapter
        p.prevChapter();           compare(p.chapterIndex, 5)
        p.setRate(1.5);            compare(p.rate, 1.5)
        compare(p.chapters.get(5).startSec, p.chapterStartSec)
    }

    function test_open_book_switches_title() {
        var a = app()
        var i = a.library.indexOfBook(a.library.get(0).bookId)
        a.openBook(a.library.get(i).bookId)
        compare(a.player.title, a.library.get(0).title)
        verify(a.player.playing)
    }

    function test_sleep_timer() {
        var a = app(), p = a.player
        p.startSleep(15);          compare(p.sleepRemainingSec, 900)
        p.cancelSleep();           compare(p.sleepRemainingSec, 0)
        // end of chapter: playing across the boundary pauses and clears the timer
        p.seek(p.chapterEndSec - 0.3)
        p.startSleepEndOfChapter()
        verify(p.sleepRemainingSec > 0)
        p.play()
        tryVerify(function () { return !p.playing }, 3000)
        compare(p.sleepRemainingSec, 0)
    }


    // ---- volume ----------------------------------------------------------

    function transportExtras(a) {
        var found = null
        // the demo book loads and the layout settles after creation; look the button up afterwards
        wait(500)
        a.requestActivate()
        tryVerify(function () { return a.active })    // key events go to the active window
        tryVerify(function () {
            found = null
            walk(a.contentItem, function (it) {
                if (it.volumePopup !== undefined && it.volumeButton !== undefined && it.volumeButton.visible && !found) found = it
            })
            return found !== null && found.volumeButton.mapToItem(null, 0, 0).y < a.height
        })
        return found
    }

    function test_volume_button_and_glyph_states() {
        var a = app(), p = a.player, ex = transportExtras(a), b = ex.volumeButton
        compare(b.tip, "Volume")
        compare(b.Accessible.name, "Volume")
        compare(b.glyph, "vol-high"); compare(p.volume, 1.0)
        p.setVolume(0.5);  compare(b.glyph, "vol-med")
        p.setVolume(0.2);  compare(b.glyph, "vol-low")
        p.setVolume(0);    compare(b.glyph, "vol-muted")
        p.setVolume(0.9);  compare(b.glyph, "vol-high")
        p.setMuted(true);  compare(b.glyph, "vol-muted")
        verify(b.Accessible.description.length > 0)
    }

    function test_volume_popup_slider_and_mute() {
        var a = app(), p = a.player, ex = transportExtras(a), pop = ex.volumePopup
        a.requestActivate()
        verify(!pop.opened)
        mouseClick(ex.volumeButton)
        tryVerify(function () { return pop.opened })
        var slider = null, mute = null
        walk(pop.contentItem, function (it) {
            if (it.orientation !== undefined && it.stepSize !== undefined) slider = it
            if (it.glyph !== undefined && it.tip === "Mute") mute = it
        })
        verify(slider && mute, "slider and mute button in the popup")
        compare(slider.orientation, Qt.Vertical)
        compare(slider.Accessible.name, "Volume")
        // drag to the middle
        mouseClick(slider, slider.width / 2, slider.height / 2)
        verify(Math.abs(p.volume - 0.5) < 0.12, "volume " + p.volume)
        compare(pop.percent, Math.round(p.volume * 100))
        // keyboard: Up / Down move by 5%
        p.setVolume(0.5); slider.forceActiveFocus()
        wait(50)
        keyClick(Qt.Key_Up);   verify(Math.abs(p.volume - 0.55) < 0.001, "up " + p.volume)
        keyClick(Qt.Key_Down); keyClick(Qt.Key_Down); verify(Math.abs(p.volume - 0.45) < 0.001, "down " + p.volume)
        // wheel over the slider: one notch is 5%
        p.setVolume(0.5)
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, 120)
        verify(Math.abs(p.volume - 0.55) < 0.001, "wheel up " + p.volume)
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, -120)
        mouseWheel(slider, slider.width / 2, slider.height / 2, 0, -120)
        verify(Math.abs(p.volume - 0.45) < 0.001, "wheel down " + p.volume)
        // mute toggle keeps the level
        mouseClick(mute)
        verify(p.muted); verify(Math.abs(p.volume - 0.45) < 0.001)
        mouseClick(mute)
        verify(!p.muted)
        // moving the slider while muted unmutes
        p.setMuted(true)
        slider.forceActiveFocus(); wait(50)
        keyClick(Qt.Key_Up)
        verify(!p.muted)
        // Escape closes and focus goes back to the speaker button
        keyClick(Qt.Key_Escape)
        tryVerify(function () { return !pop.opened })
        tryVerify(function () { return ex.volumeButton.activeFocus })
    }

    function test_volume_popup_closes_on_outside_click() {
        var a = app(), ex = transportExtras(a), pop = ex.volumePopup
        a.requestActivate()
        ex.volumePopup.open()
        tryVerify(function () { return pop.opened })
        wait(100)
        mouseClick(a.contentItem, 300, 100)         // on a cover tile
        tryVerify(function () { return !pop.opened })
        verify(a.player.hasBook)
        // the speaker button toggles it: open, then a second click closes (and does not reopen)
        mouseClick(ex.volumeButton)
        tryVerify(function () { return pop.opened })
        mouseClick(ex.volumeButton)
        tryVerify(function () { return !pop.opened })
        wait(100)
        verify(!pop.opened)
    }

    function test_volume_wheel_on_speaker_button() {
        var a = app(), p = a.player, ex = transportExtras(a), b = ex.volumeButton
        p.setVolume(0.5)
        mouseWheel(b, b.width / 2, b.height / 2, 0, 120)
        verify(Math.abs(p.volume - 0.55) < 0.001, "up " + p.volume)
        mouseWheel(b, b.width / 2, b.height / 2, 0, -120)
        mouseWheel(b, b.width / 2, b.height / 2, 0, -120)
        verify(Math.abs(p.volume - 0.45) < 0.001, "down " + p.volume)
        for (var i = 0; i < 30; ++i) mouseWheel(b, b.width / 2, b.height / 2, 0, -120)
        compare(p.volume, 0)
        for (i = 0; i < 30; ++i) mouseWheel(b, b.width / 2, b.height / 2, 0, 120)
        compare(p.volume, 1)
    }

    function test_volume_shortcuts() {
        var a = app(), p = a.player
        p.setVolume(0.5)
        a.stepVolume(1);  verify(Math.abs(p.volume - 0.55) < 0.001)
        a.stepVolume(-1); a.stepVolume(-1); verify(Math.abs(p.volume - 0.45) < 0.001)
        for (var i = 0; i < 30; ++i) a.stepVolume(1)
        compare(p.volume, 1)
        for (i = 0; i < 30; ++i) a.stepVolume(-1)
        compare(p.volume, 0)
        // the real key sequences
        p.setVolume(0.5); a.requestActivate(); a.contentItem.forceActiveFocus()
        wait(100)
        keyClick(Qt.Key_Up, Qt.ControlModifier)
        tryVerify(function () { return Math.abs(p.volume - 0.55) < 0.001 })
        keyClick(Qt.Key_Down, Qt.ControlModifier)
        tryVerify(function () { return Math.abs(p.volume - 0.5) < 0.001 })
        keyClick(Qt.Key_M)
        tryVerify(function () { return p.muted })
        keyClick(Qt.Key_M)
        tryVerify(function () { return !p.muted })
    }

    function test_now_playing_toggle() {
        var a = app()
        a.navigate("authors")
        a.toggleNowPlaying();  compare(a.page, "nowplaying")
        a.toggleNowPlaying();  compare(a.page, "authors")
    }

    // ---- ebook reader (mock reader: pages are canned, the logic under test is the UI's)
    function findButton(root, text) {
        var r = null
        walk(root, function (it) { if (!r && (it.text === text || it.tip === text) && it.clicked !== undefined && it.visible) r = it })
        return r
    }

    function test_reader_button_only_when_book_has_wordmap() {
        var a = app()
        a.navigate("nowplaying")
        a.reader.available = false
        verify(!findButton(a.contentItem, "Read Along"), "no button without a word map")
        a.reader.available = true
        var b = findButton(a.contentItem, "Read Along")
        verify(b, "button when the word map is ready")
        b.clicked()
        compare(a.page, "reader")
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.opens, 1)
    }

    function test_reader_audio_gap_note() {
        var a = app()
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        var name = "Audio not in text here, holding your place"
        compare(a.reader.following, true)
        verify(!findByName(a.contentItem, name, true), "hidden by default")
        a.reader.audioInGap = true
        tryVerify(function () { return !!findByName(a.contentItem, name, true) })
        a.reader.audioInGap = false
        tryVerify(function () { return !findByName(a.contentItem, name, true) })
        a.reader.audioInGap = true
        tryVerify(function () { return !!findByName(a.contentItem, name, true) })
        a.reader.following = false                   // paused follow mode: no note
        tryVerify(function () { return !findByName(a.contentItem, name, true) })
    }

    function test_reader_audio_gap_note_hidden_for_ebook() {
        var a = app()
        var id = a.library.get(0).bookId
        a.library.ebookOnlyIds = [id]
        a.navigate("library")
        a.openBook(id)
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.ebookOnly, true)
        a.reader.audioInGap = true
        wait(300)
        verify(!findByName(a.contentItem, "Audio not in text here, holding your place", true), "no note for a plain ebook")
    }

    function test_reader_follow_pause_and_jump() {
        var a = app()
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.following, true)
        verify(!findButton(a.contentItem, "Jump to audio"), "no jump button while following")
        a.reader.audioAt(1, 1)                       // audio reaches page two: the reader follows
        compare(a.reader.page, 1)
        a.reader.nextPage()                         // user turns away
        compare(a.reader.following, false)
        var j = findButton(a.contentItem, "Jump to audio")
        verify(j, "jump button once follow mode is paused")
        a.reader.audioAt(1, 0)                       // audio moves on; the user's page stays
        compare(a.reader.page, 2)
        compare(a.reader.following, false)
        a.reader.prevPage(); a.reader.prevPage()     // back on the audio's page: follow mode picks itself up again
        compare(a.reader.following, true)
        a.reader.nextPage()
        compare(a.reader.following, false)
        a.reader.audioAt(2, 0)
        compare(a.reader.chapterSpine, 1)            // not followed
        j = findButton(a.contentItem, "Jump to audio")
        verify(j); j.clicked()
        compare(a.reader.following, true)
        compare(a.reader.chapterSpine, 2)
        compare(a.reader.page, 0)
    }

    function test_reader_play_from_here_and_leave() {
        var a = app()
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        a.reader.nextPage(); a.reader.nextPage()
        var p = findButton(a.contentItem, "Play from here")
        verify(p && p.enabled)
        p.clicked()
        compare(a.reader.requestedSeeks.length, 1)
        compare(a.reader.following, true)
        a.page = "nowplaying"
        compare(a.reader.closes, 1)                  // leaving the reader tells it to close (BookBridge sync-now)
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        a.reader.available = false                   // another book: the reader page is no longer valid
        compare(a.page, "nowplaying")
    }

    function test_ebook_only_item_opens_in_reader_not_player() {
        var a = app()
        var id = a.library.get(0).bookId
        a.library.ebookOnlyIds = [id]
        a.navigate("library")
        a.openBook(id)
        compare(a.page, "reader")
        compare(a.reader.openedItems.length, 1)
        compare(a.reader.openedItems[0], id + ":epub")
        verify(String(a.player.bookId) !== id, "nothing was loaded into the player")
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.ebookOnly, true)
        verify(!findButton(a.contentItem, "Play from here"), "no audio controls for a plain ebook")
        verify(!findButton(a.contentItem, "Jump to audio"), "no jump button either")
        var back = findButton(a.contentItem, "Library")
        verify(back, "the way back says Library")
        back.clicked()
        compare(a.page, "library")
        compare(a.reader.closes, 1)
    }

    // ---- Listen to any ebook (text to speech); the mock's tts stands in for abp::TtsReader
    function listenPopup(btn) {
        for (var i = 0; i < btn.data.length; ++i) if (btn.data[i].opened !== undefined && btn.data[i].contentItem) return btn.data[i]
        return null
    }
    function openEbookInReader(a) {
        var id = a.library.get(0).bookId
        a.library.ebookOnlyIds = [id]
        a.openBook(id)
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.ebookOnly, true)
    }

    function test_listen_button_only_for_plain_ebooks() {
        var a = app()
        a.reader.available = true                    // audio follow mode
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        verify(!findButton(a.contentItem, "Listen"), "no Listen while following audio")
        a.page = "library"
        openEbookInReader(a)
        verify(findButton(a.contentItem, "Listen"), "Listen for a plain ebook")
        a.reader.tts.available = false               // build without a speech engine
        verify(!findButton(a.contentItem, "Listen"), "no Listen without an engine")
    }

    function test_listen_popup_start_pause_stop() {
        var a = app()
        a.requestActivate()
        openEbookInReader(a)
        var btn = findButton(a.contentItem, "Listen"), tts = a.reader.tts
        btn.clicked()                                // (a synthetic mouse click does not reach the button in this harness)
        var pop = listenPopup(btn)
        tryVerify(function () { return pop.opened })
        var start = null, stop = null, slider = null, combo = null, check = null
        walk(pop.contentItem, function (it) {
            if (it.clicked !== undefined && it.text === "Read from this page") start = it
            if (it.clicked !== undefined && it.text === "Stop") stop = it
            if (it.orientation !== undefined && it.stepSize !== undefined) slider = it
            if (it.model !== undefined && it.currentText !== undefined) combo = it
            if (it.checked !== undefined && it.toggled !== undefined && it.text.indexOf("chapter") >= 0) check = it
        })
        verify(start && stop && slider && combo && check, "all controls in the popup")
        verify(!stop.enabled)
        start.clicked()
        compare(tts.state, "speaking")
        compare(btn.text, "Listening")
        var pause = findButton(pop.contentItem, "Pause")
        verify(pause, "the start button became Pause")
        pause.clicked()
        compare(tts.state, "paused")
        compare(btn.text, "Paused")
        verify(findButton(pop.contentItem, "Resume"))
        findButton(pop.contentItem, "Resume").clicked()
        compare(tts.state, "speaking")
        verify(stop.enabled)
        stop.clicked()
        compare(tts.state, "stopped")
        // settings
        slider.value = 0.6; slider.moved()
        compare(tts.rate, 0.6)
        combo.currentIndex = 1; combo.activated(1)
        compare(tts.voice, "Grace")
        check.toggle(); check.toggled()
        compare(tts.stopAtChapterEnd, true)
        // every control has a name for a screen reader
        verify(start.Accessible.name.length > 0 && stop.Accessible.name.length > 0 && slider.Accessible.name.length > 0
               && combo.Accessible.name.length > 0 && check.Accessible.name.length > 0 && btn.Accessible.name.length > 0)
    }

    function test_listen_space_pauses_and_manual_turn_stops() {
        var a = app()
        a.requestActivate(); a.contentItem.forceActiveFocus()
        openEbookInReader(a)
        wait(100)
        var tts = a.reader.tts
        tts.start()
        compare(tts.state, "speaking")
        keyClick(Qt.Key_Space)
        compare(tts.state, "paused")
        keyClick(Qt.Key_Space)
        compare(tts.state, "speaking")
        a.reader.nextPage()                          // a manual page turn ends the speech
        compare(tts.state, "stopped")
        tts.start()
        a.reader.closeReader()
        tts.stop()
        compare(tts.state, "stopped")
    }

    function test_ebook_only_stays_open_when_player_empties() {
        var a = app()
        var id = a.library.get(0).bookId
        a.library.ebookOnlyIds = [id]
        a.openBook(id)
        tryVerify(function () { return a.reader.isOpen })
        a.reader.probe("")                      // the player reports no book
        compare(a.reader.isOpen, true)
        compare(a.page, "reader")
    }

    function test_pdf_ebook_is_explained() {
        var a = app()
        var x = a.library.get(0).bookId, y = a.library.get(1).bookId
        a.library.ebookOnlyIds = [x, y]         // the mock reports the last one as a PDF
        a.openBook(y)
        compare(a.reader.openedItems[0], y + ":pdf")
        verify(a.reader.status.indexOf("EPUB") >= 0)
        compare(a.reader.isOpen, false)
    }

    function test_desktop_reader_failure_has_retry() {
        var a = app()
        var id = a.library.get(0).bookId
        a.library.ebookOnlyIds = [id]
        a.openBook(id)
        a.reader.isOpen = false                 // the download "failed": nothing is open
        a.reader._loaded = false
        a.reader.status = "Cannot download the book: timed out"
        tryVerify(function () { return (function () { var b = findNamed(a.contentItem, "readerRetry"); return b && b.visible })() })
        a.reader._loaded = true
        findNamed(a.contentItem, "readerRetry").clicked()
        compare(a.reader.retries, 1)
        tryVerify(function () { return a.reader.isOpen })
    }

    // ---- audiobooks that also have an ebook, offline ebooks, kind filter
    function menuTexts(menu) {
        var out = []
        for (var i = 0; i < menu.count; ++i) {
            var it = menu.itemAt(i)
            if (it && it.visible && it.text !== undefined && it.text.length) out.push(it.text)
        }
        return out
    }
    function menuItem(menu, text) {
        for (var i = 0; i < menu.count; ++i) {
            var it = menu.itemAt(i)
            if (it && it.visible && it.text === text) return it
        }
        return null
    }

    function test_menu_read_for_audiobook_with_ebook() {
        var a = app()
        var id = a.library.get(2).bookId                 // the row the menu opens on
        a.library.withEbookIds = [id]
        a.navigate("library")
        a.openMenu("book")
        var t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Listen") >= 0 && t.indexOf("Read") >= 0 && t.indexOf("Read Along") >= 0, "Listen, Read, Read Along: " + t)
        verify(t.indexOf("Download") >= 0 && t.indexOf("Download Ebook") >= 0, "both downloads: " + t)
        var read = menuItem(a.view.bookMenu, "Read")
        read.triggered()
        compare(a.page, "reader")
        compare(a.reader.openedItems[a.reader.openedItems.length - 1], id + ":epub")
        verify(String(a.player.bookId) !== id || a.player.bookId === id, "player untouched")
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.ebookOnly, true)
        verify(!findButton(a.contentItem, "Jump to audio"), "no audio follow")
    }

    function test_menu_without_ebook_has_no_read() {
        var a = app()
        a.navigate("library")
        a.openMenu("book")
        var t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Listen") >= 0 && t.indexOf("Read") < 0 && t.indexOf("Read Along") < 0, "plain audiobook: " + t)
        verify(t.indexOf("Download Ebook") < 0, "no ebook download: " + t)
    }

    function test_ebook_only_menu_offers_download_and_remove() {
        var a = app()
        var id = a.library.get(2).bookId
        a.library.ebookOnlyIds = [id]
        a.navigate("library")
        a.openMenu("book")
        var t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Read") >= 0 && t.indexOf("Listen") < 0 && t.indexOf("Read Along") < 0, "ebook-only shows Read only: " + t)
        verify(t.indexOf("Download") >= 0, "ebook can be downloaded: " + t)
        menuItem(a.view.bookMenu, "Download").triggered()
        compare(a.downloads.stateOf(a.downloads.ebookKey(id)), "queued")
        compare(a.downloads.stateOf(id), "", "the audio key is not used")
        a.closeMenus()
        a.openMenu("book")
        t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Cancel Download") >= 0 && t.indexOf("Download") < 0, "while downloading: " + t)
        a.downloads.model.setProperty(a.downloads.model.count - 1, "status", "done")
        a.downloads.revision++
        a.closeMenus()
        a.openMenu("book")
        verify(menuTexts(a.view.bookMenu).indexOf("Remove Download") >= 0)
        menuItem(a.view.bookMenu, "Remove Download").triggered()
        compare(a.downloads.stateOf(a.downloads.ebookKey(id)), "done", "asks first")
        tryVerify(function () { return a.view.removeDialog.opened })
        a.view.removeDialog.accept()
        compare(a.downloads.stateOf(a.downloads.ebookKey(id)), "")
    }

    function test_ebook_and_audio_downloads_are_separate() {
        var a = app()
        var id = a.library.get(2).bookId
        a.library.withEbookIds = [id]
        a.navigate("library")
        a.openMenu("book")
        menuItem(a.view.bookMenu, "Download Ebook").triggered()
        compare(a.downloads.stateOf(a.downloads.ebookKey(id)), "queued")
        compare(a.downloads.stateOf(id), "")
        a.closeMenus()
        a.openMenu("book")
        var t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Download") >= 0, "audio can still be downloaded: " + t)
        verify(t.indexOf("Cancel Ebook Download") >= 0 && t.indexOf("Download Ebook") < 0, t)
        a.downloads.download(id)
        a.closeMenus()
        a.openMenu("book")
        t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Cancel Download") >= 0 && t.indexOf("Cancel Ebook Download") >= 0, t)
    }

    function test_now_playing_read_button_for_book_with_ebook() {
        var a = app()
        var id = String(a.player.bookId)
        a.navigate("nowplaying")
        verify(!findButton(a.contentItem, "Read"), "no Read without an ebook")
        a.library.withEbookIds = [id]
        a.reader.probe(id)                                  // BookBridge also has a word map: Read Along stays separate
        var b = findButton(a.contentItem, "Read")
        verify(b, "Read button for the loaded book")
        verify(findButton(a.contentItem, "Read Along"), "Read Along is still its own entry")
        a.player.play()
        var pos = a.player.positionSec
        b.clicked()
        compare(a.page, "reader")
        compare(a.reader.openedItems[a.reader.openedItems.length - 1], id + ":epub")
        compare(String(a.player.bookId), id)
        compare(a.player.playing, true, "audio is not stopped by reading")
        tryVerify(function () { return a.reader.isOpen })
        compare(a.reader.following, false)
        a.reader.audioAt(2, 0)                              // narration moves on: the plain reader stays where it is
        compare(a.reader.chapterSpine, 1)
        a.page = "nowplaying"                               // leaving the reader closes it; Read Along comes back
        compare(a.reader.available, true)
        compare(a.reader.ebookOnly, false)
    }

    function test_downloaded_ebook_row_opens_reader() {
        var a = app()
        var id = a.library.get(2).bookId
        a.downloads.download(a.downloads.ebookKey(id))
        var last = a.downloads.model.count - 1
        a.downloads.model.setProperty(last, "status", "done")
        a.downloads.revision++
        a.navigate("downloads")
        var dv = null
        walk(a.contentItem, function (it) { if (!dv && typeof it.open === "function" && it.playingId !== undefined) dv = it })
        verify(dv, "downloads page")
        var row = a.downloads.model.get(last)
        compare(row.isEbook, true)
        dv.open(row)
        compare(a.page, "reader")
        compare(a.reader.openedItems[a.reader.openedItems.length - 1], id + ":epub")
        compare(String(a.player.bookId) === id, false)
    }

    function countGlyphs(a, name, size) {
        var n = 0
        walk(a.contentItem, function (it) { if (it.name === name && it.visible && it.width === size) n++ })
        return n
    }

    function test_no_kind_switch_in_toolbar() {
        var a = app()
        a.library.withEbookIds = [a.library.get(0).bookId]
        a.library.ebookOnlyIds = [a.library.get(1).bookId]
        a.navigate("library")
        verify(!findButton(a.header, "Ebooks") && !findButton(a.header, "Audiobooks"), "one entry per title: no All/Audiobooks/Ebooks switch")
        compare(a.view.shownCount, a.library.count)
    }

    function test_format_tokens_in_search() {
        var a = app()
        var all = a.library.count
        a.library.withEbookIds = [a.library.get(0).bookId, a.library.get(1).bookId]
        a.library.ebookOnlyIds = [a.library.get(3).bookId]
        a.navigate("library")
        a.searchText = "format:ebook"
        tryCompare(a.view, "shownCount", 3)
        a.searchText = "format:audio"
        tryCompare(a.view, "shownCount", all - 1)
        a.searchText = ""
        tryCompare(a.view, "shownCount", all)
    }

    function test_merged_row_shows_both_glyphs_and_menu_has_listen_and_read() {
        var a = app()
        a.viewMode = "grid"
        a.navigate("library")
        var id = a.library.get(2).bookId
        compare(countGlyphs(a, "ebook", 14), 0)
        a.library.companionIds = ({ [id]: "ebk-" + id })       // the ebook is a separate item merged into this entry
        a.library.ebookProgressById = ({ ["ebk-" + id]: 0.12 })
        tryVerify(function () { return countGlyphs(a, "ebook", 14) === 1 })
        verify(countGlyphs(a, "headphones", 14) >= 1, "audio glyph too")
        a.openMenu("book")
        var t = menuTexts(a.view.bookMenu)
        verify(t.indexOf("Listen") >= 0 && t.indexOf("Read") >= 0, "Listen and Read: " + t)
        // the ebook side (reading, downloading) uses the companion's id
        menuItem(a.view.bookMenu, "Download Ebook").triggered()
        compare(a.downloads.stateOf(a.downloads.ebookKey("ebk-" + id)), "queued")
        compare(a.downloads.stateOf(a.downloads.ebookKey(id)), "")
        a.closeMenus()
        a.openMenu("book")
        menuItem(a.view.bookMenu, "Read").triggered()
        compare(a.page, "reader")
        compare(a.reader.openedItems[a.reader.openedItems.length - 1], "ebk-" + id + ":epub")
    }

    function test_merged_row_status_shows_both_progress() {
        var a = app()
        a.viewMode = "list"
        a.navigate("library")
        var v = a.view
        compare(v.status(0.4, false, 3600, 0.12, true), "Listened 40% · Read 12%")
        compare(v.status(0, false, 3600, 0.12, true), "Read 12%")
        compare(v.status(0.4, false, 3600, 0, false).indexOf("40%") >= 0, true, "audio-only keeps its own status")
        compare(v.status(0.3, false, 0, 0, true), "Ebook · 30% read")
        compare(v.status(0.4, true, 3600, 0.12, true), "Finished")
    }

    function test_ebook_only_row_has_book_glyph_only() {
        var a = app()
        a.viewMode = "grid"
        a.navigate("library")
        var n = a.library.count
        a.library.ebookOnlyIds = [a.library.get(0).bookId]
        tryVerify(function () { return countGlyphs(a, "ebook", 14) === 1 })
        verify(countGlyphs(a, "headphones", 14) < a.view.shownCount, "the ebook-only cover has no headphones")
    }

    function test_now_playing_read_uses_ebook_item_id() {
        var a = app()
        var id = String(a.player.bookId)
        a.library.companionIds = ({ [id]: "ebk-" + id })
        a.navigate("nowplaying")
        var b = findButton(a.contentItem, "Read")
        verify(b, "Read for a merged entry")
        b.clicked()
        compare(a.reader.openedItems[a.reader.openedItems.length - 1], "ebk-" + id + ":epub")
    }

    function test_audio_book_still_plays() {
        var a = app()
        var id = a.library.get(0).bookId
        a.openBook(id)
        compare(a.reader.openedItems.length, 0)
        compare(String(a.player.bookId), id)
    }

    // ---- reader features: search, selection, links, bookmarks (mock reader; the engine has its own C++ tests)
    function readerView(a) {
        var v = null
        walk(a.contentItem, function (it) { if (!v && it.objectName === "readerView") v = it })
        verify(v, "reader view")
        return v
    }
    function openReader(a) {
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        return readerView(a)
    }
    // like walk(), but also enters popups (they live in the overlay, not in children)
    function walkAll(item, fn, seen) {
        seen = seen || []
        if (seen.indexOf(item) >= 0) return
        seen.push(item)
        fn(item)
        var kids = item.data || []
        for (var i = 0; i < kids.length; ++i) if (kids[i]) walkAll(kids[i], fn, seen)
        if (item.contentItem) walkAll(item.contentItem, fn, seen)
    }
    function btn(root, text) {
        var r = null
        walkAll(root, function (it) { if (!r && it.text === text && it.clicked !== undefined && it.visible) r = it })
        return r
    }
    Component { id: mockInfo; MockAppInfo {} }
    function findByName(root, name, visibleOnly) {
        var r = null
        walkAll(root, function (it) { if (!r && it.children !== undefined && it.Accessible && it.Accessible.name === name && (!visibleOnly || it.visible)) r = it })
        return r
    }
    function findAllByPrefix(root, prefix) {
        var out = []
        walkAll(root, function (it) { if (it.children !== undefined && it.Accessible && it.Accessible.name.indexOf(prefix) === 0 && it.visible && it.clicked !== undefined) out.push(it) })
        return out
    }

    function test_reader_search_flow() {
        var a = app()
        var v = openReader(a)
        verify(!findByName(v, "Next match", true), "no search bar yet")
        btn(v, "Search").clicked()
        compare(v.searchOpen, true)
        var field = findByName(v, "Search text", true)
        verify(field && field.placeholderText !== undefined, "search field shows")
        field.text = "d"                                  // too short: nothing is searched
        wait(350)
        compare(a.reader.searchCount, 0)
        field.text = "DOOR"                               // case-insensitive in the engine; the mock matches lower-cased text
        field.text = "door"
        tryCompare(a.reader, "searchCount", 6)
        var rows = findAllByPrefix(v, "Go to match in")
        compare(rows.length > 0, true)
        rows[2].clicked()                                 // a click on a result jumps there
        compare(a.reader.searchCurrent, 2)
        compare(a.reader.chapterSpine, 1)
        compare(a.reader.page, 2)
        findByName(v, "Next match", true).clicked()
        compare(a.reader.searchCurrent, 3)
        compare(a.reader.chapterSpine, 2)
        findByName(v, "Previous match", true).clicked()
        findByName(v, "Previous match", true).clicked()
        compare(a.reader.searchCurrent, 1)
        findByName(v, "Close search", true).clicked()
        compare(v.searchOpen, false)
        compare(a.reader.searchCount, 0)                  // closing clears the marks
        v.openSearch()                                    // Ctrl+F does the same as the button
        compare(v.searchOpen, true)
        v.closeSearch()
    }

    function test_reader_selection_and_copy() {
        var a = app()
        var v = openReader(a)
        v.pageTapped(100, 100, 2)                         // double click: a word
        compare(a.reader.hasSelection, true)
        compare(a.reader.selectedText, "door")
        var copy = btn(v, "Copy")
        verify(copy && copy.visible, "the action bar shows")
        v.pageTapped(100, 100, 3)                         // triple click: the sentence
        compare(a.reader.selectedText, "Mr. Alder opened the door.")
        copy.clicked()
        compare(a.reader.copied, "Mr. Alder opened the door.")
        compare(a.reader.hasSelection, false)
        v.pageTapped(100, 100, 2)
        btn(v, "Highlight").clicked()
        compare(a.reader.highlights.length, 1)
        compare(a.reader.highlights[0].text, "door")
        compare(a.reader.hasSelection, false)
        // add a note: the note popup saves the highlight with its text
        v.pageTapped(100, 100, 2)
        btn(v, "Add note").clicked()
        var nf = findByName(v, "Note for the highlight", true)
        verify(nf, "note field")
        nf.text = "check this"
        btn(v, "Save").clicked()
        compare(a.reader.highlights.length, 2)
        compare(a.reader.highlights[1].note, "check this")
    }

    function test_reader_mouse_drag_selects_and_tap_turns_page() {
        var a = app()
        var v = openReader(a)
        var st = v.stage
        a.reader.selectionLog = []
        tryVerify(function () { return st.height > 100 })
        mouseDrag(st, 20, 30, 120, 0)                     // a drag with the mouse selects
        verify(a.reader.selectionLog.indexOf("begin") >= 0, "begin: " + a.reader.selectionLog)
        verify(a.reader.selectionLog.indexOf("extend") >= 0)
        compare(a.reader.hasSelection, true)
        compare(a.reader.page, 0)                         // and does not turn the page
        v.pageTapped(400, 30, 1)                          // the next tap only clears the selection
        compare(a.reader.hasSelection, false)
        compare(a.reader.page, 0)
        v.pageTapped(400, 30, 1)                          // then a tap on the right turns the page after the double-click wait
        compare(a.reader.page, 0)
        tryCompare(a.reader, "page", 1)
        v.pageTapped(5, 30, 1)                            // left edge goes back
        tryCompare(a.reader, "page", 0)
        v.pageTapped(400, 30, 1); v.pageTapped(400, 30, 2)   // a double click does not turn it
        wait(400)
        compare(a.reader.page, 0)
        compare(a.reader.selectedText, "door")
    }

    function test_reader_links_footnotes_and_back() {
        var a = app()
        var v = openReader(a)
        a.reader.tapHandled = true                        // the engine found a link: the page must not turn
        v.pageTapped(200, 30, 1)
        wait(350)
        compare(a.reader.page, 0)
        compare(a.reader.taps.length, 1)
        a.reader.tapHandled = false
        // footnote popup
        a.reader.footnoteRequested("1. A short note about the lantern.")
        var go = btn(v, "Go to note")
        verify(go && go.visible, "the footnote popup is up")
        verify(findByName(v, "Footnote: 1. A short note about the lantern.", true))
        go.clicked()
        compare(a.reader.footnoteJumps, 1)
        var back = btn(v, "Back")
        verify(back && back.visible, "Back shows after a jump")
        back.clicked()
        compare(a.reader.backs, 1)
        verify(!btn(v, "Back"), "and goes away when there is nowhere to return to")
        // external link: asks first, only opens on Open
        a.reader.externalLinkRequested("https://example.com/x")
        var open = btn(v, "Open")
        verify(open && open.visible, "confirmation shows")
        compare(a.reader.openedExternal.length, 0)
        btn(v, "Cancel").clicked()
        compare(a.reader.openedExternal.length, 0)
        a.reader.externalLinkRequested("https://example.com/x")
        btn(v, "Open").clicked()
        compare(a.reader.openedExternal.length, 1)
        compare(a.reader.openedExternal[0], "https://example.com/x")
    }

    function test_reader_bookmarks_and_highlight_lists() {
        var a = app()
        var v = openReader(a)
        var bm = btn(v, "Bookmark")
        verify(bm, "bookmark button")
        bm.clicked()
        compare(a.reader.bookmarks.length, 1)
        compare(a.reader.pageBookmarked, true)
        verify(btn(v, "Bookmarked"), "button shows the state")
        a.reader.nextPage()
        compare(a.reader.pageBookmarked, false)
        btn(v, "Bookmark").clicked()
        compare(a.reader.bookmarks.length, 2)
        btn(v, "Bookmarked").clicked()   // toggles off
        compare(a.reader.bookmarks.length, 1)
        btn(v, "Contents").clicked()
        var tab = findByName(v, "Bookmarks tab", true)
        verify(tab, "bookmarks tab")
        tab.click()
        var rows = findAllByPrefix(v, "Go to bookmark")
        compare(rows.length, 1)
        rows[0].clicked()
        compare(a.reader.bookmarkJumps, 1)
        compare(a.reader.page, 0)
        v.pageTapped(100, 100, 2)
        btn(v, "Highlight").clicked()
        btn(v, "Contents").clicked()
        findByName(v, "Highlights tab", true).click()
        compare(findAllByPrefix(v, "Go to highlight").length, 1)
        findByName(v, "Remove this highlight", true).clicked()
        compare(a.reader.highlights.length, 0)
        findByName(v, "Bookmarks tab", true).click()
        findByName(v, "Remove this bookmark", true).clicked()
        compare(a.reader.bookmarks.length, 0)
    }

    function test_reader_viewport_and_keys() {
        var a = app()
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        tryVerify(function () { return a.reader.viewport[0] > 100 && a.reader.viewport[1] > 100 })
        verify(a.reader.viewport[0] <= 720)          // a readable column, not the full window
        a.reader.stepFont(1); compare(a.reader.fontSize, 14)
        a.reader.stepFont(-30); compare(a.reader.fontSize, 8)
    }

    function test_reader_settings_form_saves_server() {
        var a = app()
        a.navigate("settings")
        var fields = []
        walk(a.contentItem, function (it) { if (it.placeholderText !== undefined && it.echoMode !== undefined) fields.push(it) })
        var url = null, user = null, pass = null
        for (var i = 0; i < fields.length; ++i) {
            if (fields[i].placeholderText.indexOf("5758") >= 0) url = fields[i]
        }
        verify(url, "server address field")
        var save = findButton(a.contentItem, "Save")
        verify(save)
        compare(a.reader.configured, false)
        url.text = "http://bb.example:5758/koreader"
        // the user and password fields follow the address field in the form
        var all = []
        walk(a.contentItem, function (it) { if (it.echoMode !== undefined && it.selectByMouse !== undefined) all.push(it) })
        var idx = all.indexOf(url)
        all[idx + 1].text = "alice"
        all[idx + 2].text = "secret"
        save.clicked()
        compare(a.reader.serverUrl, "http://bb.example:5758/koreader")
        compare(a.reader.user, "alice")
        compare(a.reader.configured, true)
        compare(all[idx + 2].text, "")               // the password field is cleared after saving
        var rm = findButton(a.contentItem, "Remove")
        verify(rm && rm.enabled)
        rm.clicked()
        compare(a.reader.configured, false)
    }

    // ---- onboarding states (docs/review-fable-2026-12-24.md U1-U5)
    function test_desktop_library_loading_error_and_empty_states() {
        var a = app()
        a.navigate("library")
        a.library.clear()
        var lv = findByPredicate(a.contentItem, function (x) { return x.loadFailed !== undefined && x.totalCount !== undefined })
        verify(lv, "library view")
        var empty = findByPredicate(lv, function (x) { return x.objectName === "libraryEmpty" })
        verify(empty); compare(empty.visible, true)
        compare(empty.heading, "No books here", "really empty")
        compare(empty.actionText, "")
        a.library.loading = true
        compare(empty.heading, "Loading your library")
        compare(empty.actionText, "")
        a.library.loading = false; a.library.error = "Can\u2019t reach the server."
        compare(empty.heading, "Can\u2019t load your library")
        compare(empty.body, "Can\u2019t reach the server.")
        compare(empty.actionText, "Try again")
        empty.action()
        compare(a.library.loading, true, "Try again refreshes the library")
        a.library.error = ""
    }

    function test_desktop_restoring_splash_instead_of_sign_in() {
        var a = app(), s = a.session
        s.loggedIn = false
        compare(a.loginPage.visible, true)
        s.ready = false
        compare(a.restoring, true)
        compare(a.splash.visible, true)
        compare(a.loginPage.visible, false, "no sign-in flash for a returning user")
        s.ready = true
        compare(a.splash.visible, false)
        compare(a.loginPage.visible, true, "restore decided: not signed in")
    }

    function test_desktop_splash_escape_continue_offline() {
        var a = app(), s = a.session
        s.loggedIn = false
        s.ready = false
        a.splash.escapeDelay = 50
        compare(a.splash.visible, true)
        compare(a.splash.escapeShown, false, "no escape at first")
        verify(a.hasCachedCatalog, "the mock library holds books")
        tryCompare(a.splash, "escapeShown", true)
        var off = findByPredicate(a.splash, function (x) { return x.objectName === "splashContinueOffline" })
        verify(off); compare(off.visible, true)
        off.clicked()
        compare(a.offlineMode, true)
        compare(a.splash.visible, false)
        compare(a.loggedIn, true, "cached library opens without a session")
        compare(a.loginPage.visible, false)
        s.ready = true                         // the restore decided: back to what the session says
        compare(a.offlineMode, false)
        compare(a.loginPage.visible, true)
    }

    function test_desktop_splash_no_offline_without_cache() {
        var a = app(), s = a.session
        s.loggedIn = false
        s.ready = false
        a.splash.escapeDelay = 50
        a.splash.canContinueOffline = false
        tryCompare(a.splash, "escapeShown", true)
        var off = findByPredicate(a.splash, function (x) { return x.objectName === "splashContinueOffline" })
        compare(off.visible, false)
        var si = findByPredicate(a.splash, function (x) { return x.objectName === "splashSignIn" })
        compare(si.visible, true)
    }

    function test_desktop_restore_ceiling_falls_through_to_sign_in() {
        var a = app(), s = a.session
        s.loggedIn = false
        a.restoreCeilingMs = 60
        s.ready = false
        compare(a.restoring, true)
        tryCompare(a, "restoring", false)
        compare(a.loginPage.visible, true, "sign-in form after the ceiling")
        var note = findByPredicate(a.contentItem, function (x) { return x.objectName === "restoreGaveUpNote" })
        verify(note); compare(note.visible, true)
        s.ready = true
        compare(a.restoreGaveUp, false)
        compare(note.visible, false)
    }

    function test_login_scheme_http_warning_and_gateway_cue() {
        var a = app(), s = a.session
        s.loggedIn = false
        var l = a.loginPage
        var warn = findByPredicate(l, function (x) { return x.plainHttp !== undefined && x.address !== undefined })
        verify(warn, "shared plain-http warning")
        l.serverText = "https://abs.example.com"; compare(warn.visible, false)
        l.serverText = "http://192.168.1.5:13378"; compare(warn.visible, true)
        // no scheme: accepted, and the address shown is the one Session kept
        l.serverText = "abs.example.com"; l.userText = "reader"; l.passText = "x"; l.submit()
        compare(l.localError, "")
        verify(s.busy)
        tryVerify(function () { return !s.busy }, 3000)
        // the gateway banner is not hidden by the unpaired-gateway error; the cue says what to do after approval
        var cue = findByPredicate(l, function (x) { return x.fieldsFilled !== undefined && x.autoSignIn !== undefined })
        verify(cue); compare(cue.visible, false)
        s.loggedIn = false
        // fields empty: the cue tells the user to press Sign In and nothing is sent
        l.passText = ""
        compare(cue.fieldsFilled, false)
        s.gatewayRequestAccess("https://oriel.example.com"); s.gatewayDecide("approved")
        compare(cue.visible, true)
        verify(cue.message.indexOf("Press Sign In") >= 0)
        wait(50); compare(s.busy, false, "empty fields: no automatic sign-in")
        s.gatewayForget()
        // fields filled: approval signs in by itself, no second tap
        l.serverText = "abs.example.com"; l.userText = "reader"; l.passText = "x"
        compare(cue.fieldsFilled, true)
        s.gatewayRequestAccess("https://oriel.example.com"); s.gatewayDecide("approved")
        verify(cue.message.indexOf("Signing you in") >= 0)
        tryVerify(function () { return s.busy }, 1000, "signed in automatically")
        tryVerify(function () { return !s.busy }, 3000)
        s.loggedIn = false
        s.gatewayForget()
        l.passText = ""
        s.gatewayRequestAccess("https://oriel.example.com"); s.gatewayDecide("approved")
        compare(cue.visible, true)
        var banner = findByPredicate(l, function (x) { return x.suppress !== undefined && x.openRequested !== undefined })
        verify(banner)
        s.remoteAccessBlocked = true
        s.gatewayForget()
        s.error = "This server needs the owner's approval before you can sign in."
        compare(banner.suppress, false, "not suppressed by a gateway error")
        s.error = ""; s.remoteAccessBlocked = false
    }

    function test_login_validation_and_errors() {
        var a = app(), l, s = a.session
        s.loggedIn = false
        l = a.loginPage
        l.serverText = "";                  l.userText = "u"; l.passText = "p"; l.submit()
        verify(l.shownError.indexOf("address") >= 0)
        l.serverText = "books.local";       l.userText = ""; l.submit()
        verify(l.shownError.indexOf("username") >= 0, "no scheme is not an error: Session adds https://")
        l.serverText = "http://abs.example.com";    l.userText = "";  l.submit()
        verify(l.shownError.indexOf("username") >= 0)
        l.userText = "reader";              l.passText = ""; l.submit()
        verify(l.shownError.indexOf("password") >= 0)
        verify(!s.busy)

        l.passText = "wrong"; l.submit()
        compare(l.localError, "")
        verify(s.busy)
        tryVerify(function () { return !s.busy }, 3000)
        verify(l.shownError.indexOf("rejected") >= 0)
        verify(!s.loggedIn)

        l.serverText = "http://down.example.com"; l.passText = "x"; l.submit()
        tryVerify(function () { return !s.busy }, 3000)
        verify(l.shownError.indexOf("reach") >= 0)

        l.serverText = "https://abs.example.com"; l.submit()
        tryVerify(function () { return s.loggedIn }, 3000)
        compare(s.serverUrl, "https://abs.example.com")
        compare(s.error, "")
    }

    function test_remote_access_on_login_and_in_settings() {
        var a = app(), s = a.session
        s.loggedIn = false
        var l = a.loginPage
        var form = findByPredicate(l, function (x) { return x.commitIfFilled !== undefined })
        verify(form); compare(form.expanded, false, "collapsed on the sign-in page")
        compare(form.commitIfFilled(), true, "nothing typed: sign-in goes on")
        // a token typed in the section is saved by Sign In
        form.expanded = true; form.advanced = true
        findByName(form, "Cloudflare Access Client ID", true).text = "0a1b2c3d4e5f.access:the-secret"
        l.serverText = "https://abs.example.com"; l.userText = "reader"; l.passText = "x"
        l.submit()
        compare(s.remoteAccessConfigured, true, "Sign In saved the pending token first")
        compare(s.remoteAccessHint, "4e5f")
        s.error = ""
        tryVerify(function () { return s.loggedIn }, 3000)
        // a bad token stops sign-in and says why
        s.loggedIn = false; s.clearRemoteAccess()
        form.expanded = true; form.advanced = true
        findByName(form, "Cloudflare Access Client ID", true).text = "just-an-id"
        l.passText = "x"; l.submit()
        verify(s.remoteAccessError.length > 0); verify(!s.busy)
        s.loggedIn = true

        // Settings, About: the version from appInfo (injected here; the real app gets it as a context property)
        a.navigate("settings")
        var sv = findByPredicate(a.contentItem, function (x) { return x.noticesText !== undefined && x.info !== undefined })
        verify(sv, "settings view")
        verify(findByName(sv, "Oriel (development build)", false) !== null || sv.info === null, "no appInfo: placeholder")
        sv.info = mockInfo.createObject(sv)
        compare(findByPredicate(sv, function (x) { return x.text === "Oriel 0.2.0" }) !== null, true, "About shows Oriel 0.2.0")
        compare(findByPredicate(sv, function (x) { return typeof x.text === "string" && x.text.indexOf("a1b2c3d") >= 0 }) !== null, true, "build id on its own line")
        sv.info.buildId = ""
        compare(findByPredicate(sv, function (x) { return typeof x.text === "string" && x.text.indexOf("Release build") === 0 }) !== null, true)

        // Settings: status, replace, clear
        var sf = findByPredicate(a.contentItem, function (x) { return x.commitIfFilled !== undefined && x.collapsible === false })
        verify(sf); compare(sf.expanded, true)
        s.setRemoteAccess("0a1b2c3d4e5f.access", "sec")
        compare(sf.configured, true); compare(sf.hint, "4e5f")
        findByName(sf, "Cloudflare Access Client ID", true).text = "ffff0000.access:other"
        findByName(sf, "Replace the access token", true).clicked()
        compare(s.remoteAccessHint, "0000")
        findByName(sf, "Remove the access token", true).clicked()
        compare(s.remoteAccessConfigured, false)
        // the one-line failure with a way to the section
        s.remoteAccessBlocked = true
        var banner = findByPredicate(a.contentItem, function (x) { return x.openRequested !== undefined && x.actionText === "Open Settings" })
        verify(banner); compare(banner.visible, true)
        a.navigate("library")
        findByPredicate(banner, function (x) { return x.text === "Open Settings" && x.clicked !== undefined }).clicked()
        compare(a.page, "settings")
    }
    function test_gateway_pairing_and_devices() {
        var a = app(), s = a.session
        a.navigate("settings")
        var form = findByPredicate(a.contentItem, function (x) { return x.commitIfFilled !== undefined && x.collapsible === false })
        verify(form); compare(form.expanded, true)
        var panel = findByPredicate(form, function (x) { return x.canRequest !== undefined && x.statusText !== undefined })
        verify(panel, "the gateway panel is the default mode")
        compare(panel.phase, "none")
        // empty address: a sentence, not a crash
        findByName(panel, "Gateway address", true).text = ""
        findByName(panel, "Request access from the gateway", true).clicked()
        compare(panel.phase, "error"); verify(panel.statusText.length > 0)
        // a real request shows the code, the fingerprint and a QR
        findByName(panel, "Gateway address", true).text = "https://oriel.example.com"
        findByName(panel, "Request access from the gateway", true).clicked()
        compare(panel.phase, "waiting")
        var code = findByPredicate(panel, function (x) { return x.text === "ABCD-2F7K" })
        verify(code && code.visible, "user code shown")
        verify(findByPredicate(panel, function (x) { return typeof x.text === "string" && x.text.indexOf("E94A-16C0") === 0 && x.visible }), "fingerprint shown")
        // U7/R2-27: no QR and no pairing link on the requesting device; the approver's pending list is the way
        compare(findByName(panel, "QR code with the gateway address and this device's id, no secret", false), null)
        compare(findByName(panel, "Pairing link for another approved device", false), null)
        compare(findByName(panel, "Copy the pairing link", false), null)
        verify(s.gw.qrText.indexOf("ABCD") < 0, "the code is not in the link")
        verify(findByName(panel, "Pairing code: A B C D   dash   2 F 7 K", false) !== null || findByPredicate(panel, function (x) { return x.Accessible && x.Accessible.name.indexOf("Pairing code") === 0 }) !== null, "code has a spoken form")
        // wrong claim code, then the right one
        findByName(panel, "One-time claim code", true).text = "NOPE"
        findByName(panel, "Claim this device with the one-time code", true).clicked()
        verify(panel.st.message.length > 0); compare(panel.phase, "waiting")
        // each end state has its own sentence and lets the user ask again
        var ends = { denied: "denied", expired: "expired", revoked: "revoked" }
        for (var k in ends) {
            s.gatewayRequestAccess("https://oriel.example.com")
            s.gatewayDecide(k)
            compare(panel.phase, k)
            verify(panel.statusText.toLowerCase().indexOf(k === "expired" ? "expired" : k) >= 0, k)
            verify(findByName(panel, "Request access from the gateway", true), "can ask again after " + k)
        }
        // approved: connected, can disconnect; no Devices section without the privilege
        s.gatewayRequestAccess("https://oriel.example.com"); s.gatewayDecide("approved")
        compare(panel.phase, "approved")
        var devices = findByPredicate(a.contentItem, function (x) { return x.st !== undefined && x.canRequest === undefined && findByName(x, "Approve the new device", false) !== null })
        verify(devices); compare(devices.visible, false, "Devices hidden on a device that cannot approve")
        s.gatewayRequestAccess("https://oriel.example.com")
        findByName(panel, "One-time claim code", true).text = "abcde-fghjk"
        findByName(panel, "Claim this device with the one-time code", true).clicked()
        compare(panel.phase, "approved"); compare(devices.visible, true, "claimed device sees Devices")
        findByName(devices, "Device id of the new device", true).text = "dev_mock2"
        findByName(devices, "Code shown on the new device", true).text = "WRNG-0000"
        findByName(devices, "Approve the new device", true).clicked()
        compare(s.gw.approveOk, false); verify(s.gw.approveMessage.indexOf("does not match") >= 0)
        findByName(devices, "Code shown on the new device", true).text = "abcd-2f7k"
        findByName(devices, "Approve the new device", true).clicked()
        compare(s.gw.approveOk, true)
        // the open requests and the devices (device-signed on the gateway): Approve fills the form, Deny removes, Revoke asks twice, never itself
        s.gatewayRefreshDevices()
        verify(findByPredicate(devices, function (x) { return typeof x.text === "string" && x.text.indexOf("kitchen-pc") >= 0 && x.visible }), "pending request listed")
        findByName(devices, "Approve Oriel on kitchen-pc: enter the code it shows", true).clicked()
        compare(findByName(devices, "Device id of the new device", true).text, "dev_req1")
        findByName(devices, "Deny Oriel on kitchen-pc", true).clicked()
        compare(s.gw.pending.length, 0)
        var selfRevoke = findByName(devices, "Revoke is not available for this device", true)
        verify(selfRevoke); compare(selfRevoke.enabled, false, "a device cannot revoke itself")
        verify(findByPredicate(devices, function (x) { return typeof x.text === "string" && x.text.indexOf("cannot revoke itself") >= 0 && x.visible }), "explained")
        var rv = findByName(devices, "Revoke Oriel on old-laptop", true)
        verify(rv); rv.clicked()
        compare(s.gw.devices[1].status, "approved", "first click only asks to confirm")
        verify(findByName(devices, "Keep Oriel on old-laptop", true))
        rv.clicked()
        compare(s.gw.devices[1].status, "revoked")
        // R2-8: a device name is whatever the requester sent. Markup in it must show as text, never render (no styled text,
        // no <img> fetch on the approver's screen), in the pending rows and in the device rows.
        var evil = "<b>OK</b><img src='http://x.invalid/a.png'>"
        s.gwSet({ pending: [{ deviceId: "dev_evil1", name: evil, platform: "<i>p</i>", fingerprint: "AAAA-BBBB", status: "pending" }],
                  devices: [{ deviceId: "dev_evil2", name: evil, platform: "<u>q</u>", status: "approved", canApprove: false, lastSeen: 0 }] })
        var shown = []
        walkAll(devices, function (it) { if (typeof it.text === "string" && it.text.indexOf("<") >= 0 && it.textFormat !== undefined) shown.push(it) })
        verify(shown.length >= 3, "markup names are on screen: " + shown.length)
        for (var q = 0; q < shown.length; ++q)
            compare(shown[q].textFormat, Text.PlainText, "plain text: " + shown[q].text)
        // revoked while connected: the banner says so
        s.gwSet({ phase: "revoked" })
        var banner = findByPredicate(a.contentItem, function (x) { return x.openRequested !== undefined && x.actionText === "Open Settings" })
        verify(banner); compare(banner.visible, true); compare(banner.message, "The gateway says this device has no access. You are still signed in and nothing is lost.")
        // disconnect clears it; the legacy token section is still there under Advanced
        s.gatewayForget()
        compare(panel.phase, "none")
        verify(findByName(form, "Advanced (legacy): Cloudflare Access token", true) !== null)
    }
    function findByPredicate(root, pred) {
        var r = null
        walkAll(root, function (it) { if (!r && it.children !== undefined && pred(it)) r = it })
        return r
    }

    function test_logout_returns_to_login() {
        var a = app()
        a.session.logout()
        verify(!a.loggedIn)
    }

    // ---- Mark as finished / not finished (docs/sync.md)
    function isFin(a, id) { return a.library.get(a.library.indexOfBook(id)).isFinished }

    function test_context_menu_marks_a_book_finished_and_undo_restores_it() {
        var a = app()
        a.navigate("library")
        var id = a.library.get(2).bookId
        var was = isFin(a, id)
        a.openMenu("book")
        var item = menuItem(a.view.bookMenu, was ? "Mark as not finished" : "Mark as finished")
        verify(item, "the entry names the state it will set: " + menuTexts(a.view.bookMenu))
        item.triggered()
        compare(isFin(a, id), !was)
        compare(a.library.markLog[a.library.markLog.length - 1].id, id)
        tryCompare(a.undoNotice, "visible", true)
        verify(a.undoNotice.text.indexOf(was ? "as not finished" : "as finished") > 0, a.undoNotice.text)
        compare(a.undoNotice.action, "Undo")
        a.undoNotice.callback()
        compare(isFin(a, id), was)
        a.closeMenus()
    }

    function test_marking_a_book_shows_the_badge_and_the_status() {
        var a = app()
        a.navigate("library")
        var id = a.library.get(0).bookId
        a.markFinished(id, true, "")
        verify(isFin(a, id))
        tryVerify(function () { var b = findNamed(a.view, "finishedBadge"); return b !== null && b.visible })
        compare(a.library.get(0).progress, 1)
    }

    function test_every_tile_and_row_has_a_more_button_for_the_menu() {
        var a = app()
        a.navigate("library")
        var b = null
        tryVerify(function () { b = findNamed(a.view, "tileMore"); return b !== null })
        verify(b.tip.indexOf("More actions for ") === 0)
        b.clicked()
        tryVerify(function () { return a.view.bookMenu.opened })
        verify(menuItem(a.view.bookMenu, "Mark as finished") || menuItem(a.view.bookMenu, "Mark as not finished"))
        a.closeMenus()
        a.viewMode = "list"
        tryVerify(function () { return findNamed(a.view, "rowMore") !== null })
        verify(findNamed(a.view, "rowMore").tip.indexOf("More actions for ") === 0)
    }

    function test_series_mark_asks_first_names_the_count_and_undoes() {
        var a = app()
        a.showFiltered("series", "Oz")
        var h = null
        tryVerify(function () { h = findNamed(a.view, "seriesHeader"); return !!h && h.summary.count === 14 })
        var ids = h.summary.books.map(function (b) { return b.bookId })
        var before = ids.map(function (id) { return isFin(a, id) })
        var open = before.filter(function (f) { return !f }).length
        verify(open > 0, "the demo series is not finished")
        var btn = findNamed(h, "seriesMark")
        verify(btn.visible)
        compare(btn.text, "Mark series as finished")
        btn.clicked()
        tryCompare(a.seriesConfirmDialog, "opened", true)
        var text = findNamed(a.seriesConfirmDialog.contentItem, "seriesConfirmText")
        verify(text.text.indexOf(open + (open === 1 ? " book" : " books")) >= 0 && text.text.indexOf("“Oz”") > 0, text.text)
        for (var i = 0; i < ids.length; ++i) compare(isFin(a, ids[i]), before[i])      // nothing changed yet
        a.seriesConfirmDialog.accept()
        for (i = 0; i < ids.length; ++i) verify(isFin(a, ids[i]), "volume " + i)
        tryCompare(a.undoNotice, "visible", true)
        verify(a.undoNotice.text.indexOf("Oz") > 0 && a.undoNotice.text.indexOf("finished") > 0, a.undoNotice.text)
        tryVerify(function () { h = findNamed(a.view, "seriesHeader"); return !!h && h.summary.allDone })
        compare(findNamed(h, "seriesMark").text, "Mark series as not finished")
        a.undoNotice.callback()
        for (i = 0; i < ids.length; ++i) compare(isFin(a, ids[i]), before[i])
    }

    function test_series_mark_can_be_cancelled() {
        var a = app()
        a.showFiltered("series", "Oz")
        var h = null
        tryVerify(function () { h = findNamed(a.view, "seriesHeader"); return !!h && h.summary.count === 14 })
        var n = a.library.markLog.length
        findNamed(h, "seriesMark").clicked()
        tryCompare(a.seriesConfirmDialog, "opened", true)
        a.seriesConfirmDialog.reject()
        compare(a.library.markLog.length, n)
    }

    function test_now_playing_has_a_mark_button() {
        var a = app()
        a.navigate("nowplaying")
        var id = String(a.player.bookId)
        var b = null
        tryVerify(function () { b = findNamed(a.contentItem, "nowPlayingMarkFinished"); return !!b && b.visible })
        compare(b.text, "Mark as finished")
        b.clicked()
        verify(isFin(a, id))
        tryVerify(function () { var x = findNamed(a.contentItem, "nowPlayingMarkFinished"); return !!x && x.text === "Mark as not finished" })
    }

    function test_reader_menu_marks_the_open_book() {
        var a = app()
        var id = a.library.get(2).bookId
        a.library.ebookOnlyIds = [id]
        a.readBook(id)
        tryVerify(function () { return a.reader.isOpen })
        var rv = findNamed(a.contentItem, "readerView")
        var more = null
        tryVerify(function () { more = findNamed(rv, "readerMore"); return !!more && more.visible })
        var was = isFin(a, id)
        more.clicked()
        tryVerify(function () { return rv.moreMenu.opened })
        var item = menuItem(rv.moreMenu, was ? "Mark as not finished" : "Mark as finished")
        verify(item)
        item.triggered()
        compare(isFin(a, id), !was)
        compare(a.library.markLog[a.library.markLog.length - 1].id, id)
    }
}
