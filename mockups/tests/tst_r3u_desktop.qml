import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// Round 3 UX review, desktop shell: the progress handle during a drag (R3U-16), playback and offline notices (R3U-1,
// R3U-14), download reasons (R3U-27), the restore escape (R3U-9) and a session that ends (R3U-10).
TestCase {
    id: tc
    name: "DesktopR3U"
    when: windowShown
    visible: true
    width: 700; height: 200

    QtObject {
        id: pl
        property bool hasBook: true
        property real positionSec: 600
        property real durationSec: 36000
        property real chapterStartSec: 0
        property real chapterEndSec: 36000
        property var seeks: []
        signal seeked(real sec)
        signal positionChanged()
        function seek(s) { seeks.push(s); positionSec = s; positionChanged(); seeked(s) }
        function skip(d) { seek(positionSec + d) }
    }
    Component { id: scC; Scrubber { width: 600; player: pl; touch: false } }
    Component { id: appC; MockMain {} }

    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }
    function named(a, n) { return find(a.contentItem, function (x) { return x.objectName === n }) }
    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "app created")
        a.width = 1120; a.height = 740
        waitForRendering(a.contentItem, 3000)
        return a
    }

    // ---- R3U-16 ---------------------------------------------------------------------------------------------------------------------
    function test_progress_handle_is_not_pulled_back_during_a_drag() {
        Theme.tapToSeek = false
        pl.positionSec = 600; pl.seeks = []
        var sc = createTemporaryObject(scC, tc)
        verify(sc); waitForRendering(sc)
        var sl = sc.activeSlider
        var h = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, sl.height / 2)
        mousePress(tc, h.x, h.y)
        verify(sl.pressed)
        mouseMove(tc, h.x + 150, h.y)
        var dragged = sl.value
        verify(dragged > 3000, "dragged a long way: " + dragged)
        pl.positionSec = 601; pl.positionChanged()        // a playback tick while the handle is held
        pl.positionSec = 602; pl.positionChanged()
        compare(sl.value, dragged, "the handle stays under the pointer")
        mouseRelease(tc, h.x + 150, h.y)
        compare(pl.seeks.length, 1)
        verify(Math.abs(pl.seeks[0] - dragged) < 1, "seek goes to where the handle was released: " + pl.seeks[0])
        // and it follows the player again afterwards
        pl.positionSec = 5000; pl.positionChanged()
        tryCompare(sl, "value", 5000)
    }

    // ---- R3U-1, R3U-14 ----------------------------------------------------------------------------------------------------------------
    function test_error_loading_and_offline_show_on_the_desktop() {
        var a = app()
        var st = named(a, "playbackStatus")
        verify(st)
        compare(st.visible, false)
        a.player.failLoadWith = "This book has no audio files."
        a.openBook(a.library.get(1).bookId)
        tryCompare(st, "visible", true)
        verify(named(a, "playbackStatusText").text.indexOf("no audio files") >= 0)
        verify(named(a, "playbackStatusRetry").visible)
        waitForRendering(st)
        mouseClick(named(a, "playbackStatusDismiss"))
        tryCompare(st, "visible", false)
        a.player.loading = true
        tryCompare(st, "visible", true)
        a.player.loading = false
        var n = named(a, "offlineNotice")
        compare(n.visible, false)
        a.library.error = "Cannot reach server"
        tryCompare(n, "visible", true)
        a.library.error = ""
    }

    // ---- R3U-27 -----------------------------------------------------------------------------------------------------------------------------
    function test_desktop_download_row_says_why() {
        var a = app()
        var id = a.library.get(2).bookId
        a.downloads.removeAll()
        a.downloads.download(id)
        var i = a.downloads._row(id)
        a.downloads.model.setProperty(i, "status", "failed")
        a.downloads.model.setProperty(i, "error", "Not enough storage")
        a.downloads.revision++
        a.navigate("downloads")
        var row = null
        tryVerify(function () { row = find(a.contentItem, function (x) { return x.err !== undefined && x.bookId === id }); return row !== null }, 3000)
        tryCompare(row, "err", "Not enough storage")
        verify(find(row, function (x) { return typeof x.text === "string" && x.text === "Download failed: Not enough storage" }), "reason is on the row")
    }

    // ---- R3U-9 --------------------------------------------------------------------------------------------------------------------------------
    function test_restore_escape_gives_a_working_form_and_continue_offline() {
        var a = app()
        a.session.loggedIn = false; a.session.busy = true; a.session.ready = false
        tryCompare(a, "restoring", true)
        a.splash.waited = true
        mouseClick(named(a, "splashSignIn"))
        tryCompare(a, "restoreGaveUp", true)
        compare(a.loginPage.busy, false)
        var off = named(a, "gaveUpContinueOffline")
        verify(off.visible)
        mouseClick(off)
        compare(a.loggedIn, true)
    }

    // ---- R3U-10 ---------------------------------------------------------------------------------------------------------------------------------
    function test_sign_out_resets_the_page_and_filters() {
        var a = app()
        a.navigate("settings")
        a.searchText = "dra"
        a.session.loggedIn = false
        a.session.loggedIn = true
        compare(a.page, "library")
        compare(a.searchText, "")
    }
}
