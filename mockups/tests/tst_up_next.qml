import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// The end-of-book prompt "Up next in <series>: <title>" with Play and Dismiss, on the phone (Now Playing sheet in the real
// shell) and on the desktop (Now Playing page). Alice #1 is followed by Through the Looking-Glass; the Case-Book of Sherlock
// Holmes (#9) is the last of its series.
TestCase {
    id: tc
    name: "UpNext"
    when: windowShown
    visible: true
    width: 360; height: 800

    Component { id: mobileC; MockMobileMain {} }
    Component { id: deskC; MockMain {} }

    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }
    function byName(root, name) { return find(root, function (it) { return it.visible && it.objectName === name }) }
    function anyByName(root, name) { return find(root, function (it) { return it.objectName === name }) }
    function settled(item) {
        var last = -1, n = 0
        tryVerify(function () {
            var y = item.mapToItem(null, 0, 0).y
            n = Math.abs(y - last) < 0.5 ? n + 1 : 0
            last = y
            return n >= 3
        }, 5000)
    }

    // press a control once its sheet or page has stopped moving
    function press(root, name) {
        tryVerify(function () { return byName(root, name) !== null }, 5000)
        settled(byName(root, name))
        mouseClick(byName(root, name))
    }

    function mobile() {
        var a = createTemporaryObject(mobileC, null)
        verify(a, "app")
        a.width = 360; a.height = 800
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function desktop() {
        var a = createTemporaryObject(deskC, null)
        verify(a, "app")
        a.width = 1100; a.height = 760
        waitForRendering(a.contentItem, 3000)
        return a
    }
    // load a book near its end and let it finish the way playback does
    function finishBook(a, prefix) {
        var id = a.player.ids(prefix)
        a.player.loadBook(id)
        a.player.seek(a.player.durationSec - 0.1)
        a.player.play()
        tryCompare(a.player, "finished", true, 3000)
        return id
    }
    function reFinish(a) {
        a.player.seek(a.player.durationSec - 0.1); a.player.play()
        tryCompare(a.player, "finished", true, 3000)
    }

    // ---- mock layer -----------------------------------------------------------------------------------------
    function test_mock_next_in_series() {
        var a = mobile(), lib = a.library
        var n = lib.nextInSeries(a.player.ids("Alice"))
        compare(n.title, "Through the Looking-Glass")
        compare(n.series, "Alice")
        compare(n.bookId, a.player.ids("Through the Looking"))
        compare(Object.keys(lib.nextInSeries(a.player.ids("The Case-Book"))).length, 0)
        compare(Object.keys(lib.nextInSeries("nope")).length, 0)
    }

    // ---- phone ----------------------------------------------------------------------------------------------
    function test_phone_prompt_shows_only_when_finished_and_play_loads_next() {
        var a = mobile()
        a.player.loadBook(a.player.ids("Alice"))
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return anyByName(sheet, "upNextPrompt") !== null })
        verify(!byName(sheet, "upNextPrompt"), "not finished: no prompt")
        reFinish(a)
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null })
        compare(byName(sheet, "upNextText").text, "Up next in Alice: Through the Looking-Glass")
        verify(byName(sheet, "upNextPlay") && byName(sheet, "upNextDismiss"))
        press(sheet, "upNextPlay")
        compare(a.player.bookId, a.player.ids("Through the Looking"))
        compare(a.player.finished, false)
        compare(a.player.playing, true)
        tryVerify(function () { return byName(sheet, "upNextPrompt") === null })
    }

    function test_phone_dismiss_hides_it_and_a_new_finish_shows_it_again() {
        var a = mobile()
        finishBook(a, "Alice")
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return byName(sheet, "upNextDismiss") !== null })
        press(sheet, "upNextDismiss")
        tryVerify(function () { return byName(sheet, "upNextPrompt") === null })
        compare(a.player.bookId, a.player.ids("Alice"), "dismiss does not change the book")
        a.player.seek(10)                                   // leaves the end: finished drops
        compare(a.player.finished, false)
        reFinish(a)
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null })
    }

    function test_phone_no_next_book_no_prompt() {
        var a = mobile()
        finishBook(a, "The Case-Book")
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return anyByName(sheet, "chaptersTile") !== null })
        wait(200)
        verify(!byName(sheet, "upNextPrompt"), "last book of its series")
        finishBook(a, "Dracula")                            // a book without a series
        wait(200)
        verify(!byName(sheet, "upNextPrompt"), "no series")
    }

    function test_phone_hides_when_the_user_seeks_plays_or_changes_book() {
        var a = mobile()
        finishBook(a, "Alice")
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null })
        a.player.seek(100)
        tryVerify(function () { return byName(sheet, "upNextPrompt") === null }, 3000, "seek")
        reFinish(a)
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null })
        a.player.pause()
        a.player.play()                                     // play after the end
        tryVerify(function () { return byName(sheet, "upNextPrompt") === null }, 3000, "play")
        reFinish(a)
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null })
        a.player.loadBook(a.player.ids("Dracula"))
        tryVerify(function () { return byName(sheet, "upNextPrompt") === null }, 3000, "book change")
    }

    // the prompt and the "Marked finished" notice: the notice rests above the prompt, which stays tappable
    function test_phone_notice_does_not_cover_the_prompt_or_the_tiles() {
        var a = mobile()
        finishBook(a, "Alice")
        a.openNowPlaying()
        var sheet = a.nowPlayingSheet
        tryVerify(function () { return byName(sheet, "upNextPrompt") !== null && byName(sheet, "chaptersTile") !== null })
        settled(byName(sheet, "chaptersTile"))
        a.snackbar.dismiss()                                // the "Jumped from" notice of the seek above
        tryCompare(a.snackbar, "shown", false)
        a.finishedActions.toggle(a.player.bookId, "Alice")   // the same helper the long-press sheet calls
        tryCompare(a.snackbar, "shown", true)
        var p = byName(sheet, "upNextPrompt"), pp = p.mapToItem(null, 0, 0), sp = a.snackbar.mapToItem(null, 0, 0)
        verify(sp.y + a.snackbar.height <= pp.y + 0.5, "notice " + sp.y + "+" + a.snackbar.height + " covers the prompt at " + pp.y)
        var tp = byName(sheet, "chaptersTile").mapToItem(null, 0, 0)
        verify(sp.y + a.snackbar.height <= tp.y + 0.5, "notice covers the action tiles")
        verify(byName(sheet, "upNextPrompt") !== null, "the notice does not remove the prompt")
        press(sheet, "upNextPlay")
        compare(a.player.bookId, a.player.ids("Through the Looking"))
    }

    // ---- desktop --------------------------------------------------------------------------------------------
    function test_desktop_prompt_play_and_dismiss() {
        var a = desktop()
        finishBook(a, "Alice")
        a.navigate("nowplaying")
        var root = a.contentItem
        tryVerify(function () { return byName(root, "upNextPrompt") !== null }, 5000)
        compare(byName(root, "upNextText").text, "Up next in Alice: Through the Looking-Glass")
        press(root, "upNextDismiss")
        tryVerify(function () { return byName(root, "upNextPrompt") === null })
        compare(a.player.bookId, a.player.ids("Alice"))
        a.player.seek(10)
        reFinish(a)
        tryVerify(function () { return byName(root, "upNextPrompt") !== null })
        press(root, "upNextPlay")
        compare(a.player.bookId, a.player.ids("Through the Looking"))
        compare(a.player.finished, false)
        compare(a.player.playing, true)
        tryVerify(function () { return byName(root, "upNextPrompt") === null })
    }

    function test_desktop_no_next_book_no_prompt() {
        var a = desktop()
        finishBook(a, "The Case-Book")
        a.navigate("nowplaying")
        wait(300)
        verify(!byName(a.contentItem, "upNextPrompt"))
    }
}
