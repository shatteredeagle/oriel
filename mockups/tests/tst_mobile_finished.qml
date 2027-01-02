import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// "Finished" on the phone, through the real shell (MobileWindow + FinishedActions) with a merged audio + ebook title.
// Now Playing has no Finished action (it was too easy to hit by accident); a long press on the library tile opens the book
// sheet, whose "Mark as finished / not finished" entry marks the book and shows the notice with Undo.
TestCase {
    id: tc
    name: "MobileFinished"
    when: windowShown
    visible: true
    width: 360; height: 800

    Component { id: appC; MockMobileMain {} }

    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "app")
        a.width = 360; a.height = 800
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }
    function byName(root, name) { return find(root, function (it) { return it.visible && it.objectName === name }) }
    function anyByName(root, name) { return find(root, function (it) { return it.objectName === name }) }

    // a merged title: the entry is the audiobook, its ebook is a companion item with its own id
    function merged(a) {
        var id = a.player.ids("Pride")
        var cp = {}; cp[id] = "ebook-of-" + id
        a.library.companionIds = cp
        a.library.withEbookIds = [id]
        return id
    }
    function longPress(item, x, y, a) {
        mousePress(item, x, y)
        wait(Qt.styleHints.mousePressAndHoldInterval + 200)
        tryVerify(function () { return a.sheetHost.entries.length > 0 }, 5000, "the press-and-hold fired")
        mouseRelease(item, x, y)
        return a.sheetHost
    }
    // the library tab, and the grid cell of one book (found by its accessible "more" element)
    function tileOf(a) {
        a.selectTab(1)
        var cell = null
        tryVerify(function () {
            cell = find(a.contentItem, function (x) { if (!(x.objectName === "tileMore" && x.visible && x.parent && x.parent.bookId !== undefined)) return false
                var p = x.parent.mapToItem(null, x.parent.width / 2, 40)
                return p.x > 0 && p.x < a.width && p.y > 0 && p.y < a.height - 120 })
            return cell !== null
        }, 5000, "the tile of the book")
        var c = cell.parent
        waitForRendering(c)
        var last = -1, n = 0                                // the page has slid in: the cell stops moving
        tryVerify(function () { var y = c.mapToItem(null, 0, 0).y; n = Math.abs(y - last) < 0.5 ? n + 1 : 0; last = y; return n >= 3 }, 5000)
        return c
    }

    function test_now_playing_has_no_finished_action() {
        var a = app(), id = merged(a)
        a.player.loadBook(id)
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        verify(sheet, "sheet")
        tryVerify(function () { return byName(sheet, "chaptersTile") !== null })
        verify(!anyByName(sheet, "finishedTile"), "no Finished tile on Now Playing")
        verify(!find(sheet, function (x) { return x.caption === "Finished" }), "no tile captioned Finished")
    }

    // the long press is the way to mark a book: sheet entry, notice with Undo, and back again
    function test_tile_long_press_marks_and_undo_reverts() {
        var a = app(), lib = a.library
        var cell = tileOf(a), id = cell.bookId
        verify(!lib.isFinishedBook(id))
        var sh = longPress(cell, cell.width / 2, 40, a)
        var e = byName(sh, "bookEntry-markFinished")
        verify(e, "the sheet offers Mark as finished")
        compare(e.text, "Mark as finished")
        mouseClick(e)
        tryVerify(function () { return lib.isFinishedBook(id) })
        tryCompare(a.snackbar, "shown", true)
        verify(a.snackbar.text.indexOf("as finished") > 0, a.snackbar.text)
        compare(a.snackbar.actionText, "Undo")
        a.snackbar.callback()                               // what a tap on Undo runs
        verify(!lib.isFinishedBook(id), "Undo puts it back")
        a.snackbar.dismiss()
        tryCompare(a.snackbar, "shown", false)
        tryCompare(a.sheetHost.entries, "length", 0)
        // and the other direction: finished books offer "Mark as not finished"
        longPress(cell, cell.width / 2, 40, a)
        mouseClick(byName(a.sheetHost, "bookEntry-markFinished"))
        tryVerify(function () { return lib.isFinishedBook(id) })
        a.snackbar.dismiss()
        tryCompare(a.snackbar, "shown", false)
        tryCompare(a.sheetHost.entries, "length", 0)
        longPress(cell, cell.width / 2, 40, a)
        compare(byName(a.sheetHost, "bookEntry-markFinished").text, "Mark as not finished")
        mouseClick(byName(a.sheetHost, "bookEntry-markFinished"))
        tryVerify(function () { return !lib.isFinishedBook(id) })
        verify(a.snackbar.text.indexOf("as not finished") > 0, a.snackbar.text)
    }

    // screen readers have no long press: the same sheet opens from the tile's accessible "More actions" element
    function test_tile_more_is_an_accessible_action() {
        var a = app()
        var cell = tileOf(a)
        var more = find(cell, function (x) { return x.objectName === "tileMore" })
        verify(more && more.Accessible.name.indexOf("More actions for") === 0)
        compare(more.Accessible.role, Accessible.Button)
    }
}
