import QtQuick
import QtQuick.Controls
import QtTest
import QtCore
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// Round 3 UX review, phone shell: the Back key after a sheet (R3U-2), one Prefs store (R3U-3), a downloaded ebook (R3U-4),
// the first tile tap (R3U-8), the restore splash escape (R3U-9), a session that ends under a sheet (R3U-10), the playback
// and offline notices (R3U-1, R3U-14), download reasons (R3U-27) and the remembered speed (R3U-30).
TestCase {
    id: tc
    name: "MobileR3U"
    when: windowShown

    Component { id: appC; MockMobileMain {} }
    Component { id: sheetC; ChoiceSheet { title: "Pick"; options: [{ text: "A", value: 1 }, { text: "B", value: 2 }]; current: 1 } }
    Component { id: prefsC; Prefs {} }

    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "mobile app created")
        a.width = 360; a.height = 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }
    function named(a, n) { return find(a.contentItem, function (x) { return x.objectName === n }) }
    // the app window must hold the keyboard focus for a real key press
    function activate(a) { a.requestActivate(); tryVerify(function () { return a.active }, 3000) }
    function bookId(a, prefix) { return a.player.ids(prefix) }

    // ---- R3U-2: the real Back key, after sheets have closed ---------------------------------------------------------------
    function test_back_key_after_a_sheet_closed_still_pops_the_page() {
        var a = app(); activate(a)
        a.openBook(a.library.get(0).bookId)
        tryCompare(a.currentStack, "depth", 2)
        var s = a.openSheet(sheetC, {})
        tryCompare(s, "isOpen", true)
        keyClick(Qt.Key_Back)                    // while the sheet is up: closes it
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
        compare(a.currentStack.depth, 2)
        keyClick(Qt.Key_Back)                    // the sheet is gone: this must reach handleBack() and pop the page
        tryCompare(a.currentStack, "depth", 1)
    }

    function test_back_key_after_now_playing_sub_sheet() {
        var a = app(); activate(a)
        a.openNowPlaying()
        tryCompare(a, "nowPlayingOpen", true)
        var s = a.openSheet(sheetC, {})
        tryCompare(s, "isOpen", true)
        keyClick(Qt.Key_Back)                    // closes the sub sheet
        tryVerify(function () { return a.sheetHost.entries.length === 1 })
        keyClick(Qt.Key_Back)                    // Now Playing: must still be handled
        tryCompare(a, "nowPlayingOpen", false)
    }

    // ---- R3U-3: one store, only the changed key is written ---------------------------------------------------------------
    function test_two_prefs_over_one_store_do_not_overwrite_each_other() {
        var saved = Qt.application.organization
        Qt.application.organization = "oriel-r3u-test"
        try {
            var p1 = createTemporaryObject(prefsC, tc), p2 = createTemporaryObject(prefsC, tc)
            p1.skipForward = 45
            p1.setRateFor("book-x", 1.5)
            p2.sortKey = 3                         // p2 still holds skipForward = 30 and no remembered rates
            p2.sortDescending = true
            var p3
            tryVerify(function () {
                p3 = createTemporaryObject(prefsC, tc)
                return p3.skipForward === 45 && p3.sortKey === 3 && p3.sortDescending === true && p3.rateFor("book-x") === 1.5
            }, 3000, "all four values reached the store")
        } finally { Qt.application.organization = saved }
    }

    function test_a_sort_change_in_library_keeps_the_settings_changed_elsewhere() {
        var saved = Qt.application.organization
        Qt.application.organization = "oriel-r3u-test2"
        try {
            var a = app()
            a.selectTab(1)
            var page = a.currentStack.currentItem
            verify(page && typeof page.setSort === "function", "library page")
            a.prefs.skipForward = 45                 // the window's copy, as the Settings page changes it
            page.setSort(3, true)                    // the Library page's copy
            a.prefs.pauseOnUnplug = false            // and the window again
            var p
            tryVerify(function () {
                p = createTemporaryObject(prefsC, tc)
                return p.skipForward === 45 && p.sortKey === 3 && p.sortDescending === true && p.pauseOnUnplug === false
            }, 3000, "settings from both sides are on disk")
        } finally { Qt.application.organization = saved }
    }

    // ---- R3U-4: a downloaded ebook opens the reader, not "not in the library" ----------------------------------------------
    function test_downloaded_ebook_opens_the_reader() {
        var a = app()
        var id = bookId(a, "Dracula")
        a.library.withEbookIds = [id]
        a.reader.available = true
        var key = a.downloads.ebookKey(id)
        a.downloads.download(key)
        var i = a.downloads._row(key)
        verify(i >= 0, "ebook download row")
        a.downloads.model.setProperty(i, "status", "done")
        a.downloads.revision++
        a.selectTab(2)
        var depth = a.currentStack.depth
        var row = null
        tryVerify(function () { row = find(a.currentStack.currentItem, function (x) { return x.isEbook === true && x.bookId === key }); return row !== null }, 3000)
        mouseClick(row)
        tryCompare(a, "readerOpen", true)
        compare(a.currentStack.depth, depth, "no title page was pushed")
    }

    // ---- R3U-8: the first tile tap with nothing loaded ---------------------------------------------------------------------
    function test_first_tile_tap_opens_the_player_when_the_core_answers() {
        var a = app()
        a.player.hasBook = false; a.player.bookId = ""
        a.player.loadDelayMs = 250
        a.openBookPlayer(bookId(a, "Dracula"))
        compare(a.nowPlayingOpen, false, "nothing to show yet")
        tryCompare(a, "nowPlayingOpen", true, 3000)
        compare(a.player.bookId, bookId(a, "Dracula"))
    }

    function test_a_failed_first_load_does_not_open_the_player_later() {
        var a = app()
        a.player.hasBook = false; a.player.bookId = ""
        a.player.failLoadWith = "This book has no audio files."
        a.openBookPlayer(bookId(a, "Dracula"))
        compare(a.openPlayerWhenReady, false)
        wait(100)
        compare(a.nowPlayingOpen, false)
    }

    // ---- R3U-9: the splash escape leads to a form that works ------------------------------------------------------------------
    function test_splash_sign_in_leads_to_a_usable_form_and_continue_offline() {
        var a = app()
        a.session.loggedIn = false
        a.session.busy = true
        a.session.ready = false
        tryCompare(a, "restoring", true)
        a.splash.waited = true
        var signIn = named(a, "splashSignIn")
        verify(signIn.visible)
        mouseClick(signIn)
        tryCompare(a, "restoreGaveUp", true)
        var form = find(a.contentItem, function (x) { return x.restoreGaveUp !== undefined && x.submit !== undefined })
        verify(form && form.visible, "the sign-in form is showing")
        compare(form.busy, false, "the form is not locked by the restore that is still running")
        compare(find(form, function (x) { return x.visible && x.placeholderText !== undefined && x.enabled === false }), null, "no disabled field")
        var off = named(a, "gaveUpContinueOffline")
        verify(off.visible, "Continue offline is still there")
        mouseClick(off)
        compare(a.offlineMode, true)
        compare(a.loggedIn, true)
    }

    // ---- R3U-10: the session ends under an open sheet ---------------------------------------------------------------------------
    function test_session_end_closes_sheets_and_a_new_sign_in_starts_clean() {
        var a = app()
        a.selectTab(1)
        a.openBook(a.library.get(0).bookId)
        tryCompare(a.currentStack, "depth", 2)
        a.openNowPlaying()
        tryCompare(a, "nowPlayingOpen", true)
        a.session.loggedIn = false
        tryVerify(function () { return a.sheetHost.entries.length === 0 }, 3000)
        compare(a.nowPlayingOpen, false)
        a.session.loggedIn = true
        compare(a.tabIndex, 0, "first tab")
        compare(a.stackDepth, 1)
        a.selectTab(1)
        compare(a.currentStack.depth, 1, "the old account's pages are gone")
    }

    // ---- R3U-1: loading, buffering, failure ---------------------------------------------------------------------------------------
    function test_player_error_is_shown_with_try_again_and_dismiss() {
        var a = app()
        var st = named(a, "playbackStatus")
        verify(st, "status item")
        compare(st.visible, false)
        a.playBook(bookId(a, "Dracula"))
        compare(st.visible, false)
        a.player.failLoadWith = "Server returned HTTP 502"
        a.playBook(bookId(a, "Frankenstein"))
        tryCompare(st, "visible", true)
        verify(named(a, "playbackStatusText").text.indexOf("HTTP 502") >= 0)
        waitForRendering(st)
        var retry = named(a, "playbackStatusRetry")
        verify(retry.visible, "the shell knows what to retry")
        mouseClick(retry)                             // failLoadWith was one-shot: the second try loads
        tryCompare(a.player, "bookId", bookId(a, "Frankenstein"))
        tryCompare(st, "visible", false)
        a.player.error = "Audio output failed"
        tryCompare(st, "visible", true)
        waitForRendering(st)
        mouseClick(named(a, "playbackStatusDismiss"))
        tryCompare(st, "visible", false)
    }

    function test_loading_and_buffering_are_shown() {
        var a = app()
        var st = named(a, "playbackStatus")
        a.player.loading = true
        tryCompare(st, "visible", true)
        verify(named(a, "playbackStatusText").text.indexOf("Loading") >= 0)
        a.player.loading = false
        tryCompare(st, "visible", false)
        a.player.playing = true; a.player.buffering = true
        compare(st.visible, false, "a blink of buffering is not announced")
        tryCompare(st, "visible", true, 3000)
        verify(named(a, "playbackStatusText").text.indexOf("Buffering") >= 0)
        a.player.buffering = false
        tryCompare(st, "visible", false)
        a.player.playing = false
    }

    // ---- R3U-14: offline ----------------------------------------------------------------------------------------------------------------
    function test_offline_notice_when_the_refresh_failed_but_books_are_shown() {
        var a = app()
        var n = named(a, "offlineNotice")
        verify(n)
        compare(n.visible, false)
        a.library.error = "Cannot reach server"
        tryCompare(n, "visible", true)
        verify(named(a, "offlineNoticeText").text.indexOf("Offline") === 0)
        a.library.error = ""
        tryCompare(n, "visible", false)
    }

    // ---- R3U-27: why a download waits or failed -------------------------------------------------------------------------------------------
    function test_title_page_says_waiting_for_wifi_and_the_failure_reason() {
        var a = app()
        var id = bookId(a, "Dracula")
        a.downloads.removeAll()
        a.downloads.download(id)
        a.downloads.waitingForWifi = true
        a.openBook(id)
        tryCompare(a.currentStack, "depth", 2)
        var page = a.currentStack.currentItem
        var st = null
        tryVerify(function () { st = find(page, function (x) { return x.objectName === "dlState" }); return st !== null }, 3000)
        compare(st.text, "Waiting for Wi-Fi")
        a.downloads.waitingForWifi = false
        var i = a.downloads._row(id)
        a.downloads.model.setProperty(i, "status", "failed")
        a.downloads.model.setProperty(i, "error", "Not enough storage")
        a.downloads.revision++
        tryCompare(st, "text", "Failed: Not enough storage")
    }

    // ---- R3U-30: the remembered speed applies without Now Playing -----------------------------------------------------------------------------
    function test_remembered_speed_applies_with_now_playing_closed() {
        var a = app()
        var id = bookId(a, "Dracula")
        a.prefs.setRateFor(id, 1.5)
        compare(a.nowPlayingOpen, false)
        a.playBook(id)
        tryCompare(a.player, "bookId", id)
        compare(a.player.rate, 1.5)
        a.playBook(bookId(a, "Frankenstein"))
        tryCompare(a.player, "rate", a.prefs.defaultRate)
    }
}
