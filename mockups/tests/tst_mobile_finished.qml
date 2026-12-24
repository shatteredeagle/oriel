import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// "Finished" on the phone, through the real shell (MobileWindow + FinishedActions) with a merged audio + ebook title:
// the button, the tile and the notice follow the real state after every press.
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
    function tap(item) { mouseClick(item) }
    // the sheet has slid in: the tile stops moving
    function settled(sheet) {
        var last = -1, n = 0
        tryVerify(function () {
            var y = byName(sheet, "finishedTile").mapToItem(null, 0, 0).y
            n = Math.abs(y - last) < 0.5 ? n + 1 : 0
            last = y
            return n >= 3
        }, 5000)
    }

    // a merged title: the entry is the audiobook, its ebook is a companion item with its own id
    function merged(a) {
        var id = a.player.ids("Pride")
        var cp = {}; cp[id] = "ebook-of-" + id
        a.library.companionIds = cp
        a.library.withEbookIds = [id]
        return id
    }

    function test_now_playing_tile_alternates_and_the_notice_follows() {
        var a = app(), id = merged(a), lib = a.library
        a.player.loadBook(id)
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        verify(sheet, "sheet")
        tryVerify(function () { return byName(sheet, "finishedTile") !== null })
        settled(sheet)
        verify(!lib.isFinishedBook(id))
        for (var n = 0; n < 4; ++n) {
            var want = n % 2 === 0
            tap(byName(sheet, "finishedTile"))
            compare(lib.isFinishedBook(id), want, "press " + n)
            tryCompare(a.snackbar, "shown", true)
            verify(a.snackbar.text.indexOf(want ? "as finished" : "as not finished") > 0, "notice " + a.snackbar.text)
            tryCompare(byName(sheet, "finishedTile"), "lit", want)
            a.snackbar.dismiss()
            tryCompare(a.snackbar, "shown", false)
        }
    }

    // the tile is tapped again while the first notice is still up (its Undo button must not swallow the tap)
    function test_second_press_while_the_notice_is_showing() {
        var a = app(), id = merged(a), lib = a.library
        a.player.loadBook(id)
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return byName(sheet, "finishedTile") !== null })
        settled(sheet)
        tap(byName(sheet, "finishedTile"))
        tryCompare(a.snackbar, "shown", true)
        var t = byName(sheet, "finishedTile"), tp = t.mapToItem(null, 0, 0), sp = a.snackbar.mapToItem(null, 0, 0)
        verify(sp.y + a.snackbar.height <= tp.y || sp.x + a.snackbar.width <= tp.x || tp.x + t.width <= sp.x,
               "the notice (Undo) covers the Finished tile: tile " + tp.x + "," + tp.y + " snack " + sp.x + "," + sp.y)
        compare(lib.isFinishedBook(id), true)
        tap(byName(sheet, "finishedTile"))
        compare(lib.markLog.length, 2, JSON.stringify(lib.markLog))
        compare(lib.isFinishedBook(id), false)
        verify(a.snackbar.text.indexOf("as not finished") > 0, a.snackbar.text)
    }
}
