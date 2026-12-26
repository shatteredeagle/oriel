import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// UX round 3 leftovers: books that cannot play offline are marked (R3U-14), "Sign in" on the restore splash cancels the restore in
// the session (R3U-9), the play buttons spin while a book loads or a Play is being worked out (R3U-1), and the Menu key opens the
// book menu at the focused item (R3U-18e).
TestCase {
    id: tc
    name: "UxLeftovers"
    when: windowShown
    visible: true
    width: 700; height: 200

    Component { id: deskC; MockMain {} }
    Component { id: phoneC; MockMobileMain {} }
    Component { id: ctlC; TransportControls { player: tc.pl; continuity: tc.ct } }
    property QtObject pl: QtObject { property bool hasBook: true; property bool playing: false; property bool loading: false; function togglePlay() {} }
    property QtObject ct: QtObject { property bool pending: false }

    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }
    function named(a, n) { return find(a.contentItem, function (x) { return x.objectName === n }) }
    function desk() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1120; a.height = 740
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function phone() {
        var a = createTemporaryObject(phoneC, null)
        verify(a)
        a.width = 360; a.height = 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        return a
    }

    // ---- R3U-14: a book that is not downloaded says so while the library is the saved copy -----------------------------------------------
    function test_desktop_tiles_say_a_book_needs_the_server_when_offline() {
        var a = desk()
        a.navigate("library")
        a.downloads.removeAll()
        var lv = find(a.contentItem, function (x) { return x.seriesPage !== undefined && x.offline !== undefined })
        verify(lv)
        compare(lv.offline, false)
        a.library.error = "Cannot reach server"
        tryCompare(lv, "offline", true)
        var cell = find(lv, function (x) { return x.needsServer !== undefined && x.bookId !== undefined })
        verify(cell, "a tile is showing")
        compare(cell.needsServer, true)
        verify(cell.Accessible.name.indexOf("needs the server") > 0, cell.Accessible.name)
        compare(cell.opacity, 0.6)
        a.library.error = ""
        tryCompare(lv, "offline", false)
        compare(cell.opacity, 1)
    }
    function test_title_page_note_when_offline_and_not_downloaded() {
        var a = phone()
        var id = a.player.ids("Dracula")
        a.downloads.removeAll()
        a.openBook(id)
        tryCompare(a.currentStack, "depth", 2)
        var page = a.currentStack.currentItem
        var note = null
        tryVerify(function () { note = find(page, function (x) { return x.objectName === "needsServerNote" }); return note !== null }, 3000)
        compare(note.visible, false)
        a.library.error = "Cannot reach server"
        tryCompare(note, "visible", true)
        a.library.error = ""
        tryCompare(note, "visible", false)
    }

    // ---- R3U-9: Sign in on the splash cancels the restore ----------------------------------------------------------------------------------
    function test_splash_sign_in_cancels_the_restore_in_the_session() {
        var a = desk()
        a.session.loggedIn = false; a.session.busy = true; a.session.ready = false
        tryCompare(a, "restoring", true)
        a.splash.waited = true
        compare(a.session.cancelRestoreCalls, 0)
        mouseClick(named(a, "splashSignIn"))
        compare(a.session.cancelRestoreCalls, 1, "the session was told to drop the restore")
        compare(a.session.busy, false)
        compare(a.session.ready, true)
    }
    function test_phone_splash_sign_in_cancels_the_restore_and_the_note_is_in_the_form() {
        var a = phone()
        a.session.loggedIn = false; a.session.busy = true; a.session.ready = false
        tryCompare(a, "restoring", true)
        a.splash.waited = true
        mouseClick(named(a, "splashSignIn"))
        compare(a.session.cancelRestoreCalls, 1)
        var form = find(a.contentItem, function (x) { return x.restoreGaveUp !== undefined && x.submit !== undefined })
        verify(form && form.visible)
        // the restore gave up before the session answered: the note sits above the form's title, inside the form (no overlap)
        a.session.ready = false
        a.restoreGaveUp = true
        var note = named(a, "restoreGaveUpNote")
        verify(note); compare(note.visible, true)
        var title = find(form, function (x) { return x.text === "Connect to your server" })
        verify(title)
        wait(100)
        verify(note.mapToItem(form, 0, note.height).y <= title.mapToItem(form, 0, 0).y + 0.5, "the note ends above the title")
    }

    // ---- R3U-1: the play button spins ----------------------------------------------------------------------------------------------------
    function test_play_button_spins_while_loading_or_a_play_is_pending() {
        var c = createTemporaryObject(ctlC, tc)
        verify(c)
        var spin = find(c, function (x) { return x.objectName === "playBusy" })
        var glyph = find(c, function (x) { return x.objectName === "playGlyph" })
        verify(spin && glyph)
        compare(spin.visible, false); compare(glyph.visible, true)
        pl.loading = true
        compare(spin.visible, true); compare(glyph.visible, false)
        pl.loading = false
        ct.pending = true
        compare(spin.visible, true)
        compare(find(c, function (x) { return x.objectName === "play" }).Accessible.name, "Loading")
        ct.pending = false
        compare(spin.visible, false)
    }

    // ---- R3U-18e: the Menu key opens the menu at the focused book --------------------------------------------------------------------------------
    function test_menu_key_opens_the_book_menu_at_the_focused_tile() {
        var a = desk()
        a.navigate("library")
        a.requestActivate()
        var lv = find(a.contentItem, function (x) { return x.seriesPage !== undefined && x.popupFor !== undefined })
        verify(lv)
        var grid = find(lv, function (x) { return x.objectName === "" && x.cellWidth !== undefined && x.currentIndex !== undefined && x.visible })
        verify(grid, "the cover grid")
        grid.forceActiveFocus()
        grid.currentIndex = 1
        tryVerify(function () { return grid.currentItem !== null })
        var item = grid.currentItem
        keyClick(Qt.Key_Menu)
        tryCompare(lv.bookMenu, "visible", true)
        var at = item.mapToItem(null, item.width / 2, item.height / 2)
        var mx = lv.bookMenu.parent.mapToItem(null, lv.bookMenu.x, lv.bookMenu.y)
        verify(Math.abs(mx.x - at.x) < item.width && Math.abs(mx.y - at.y) < item.height, "the menu opens at the focused tile")
        lv.closeMenu()
    }
}
