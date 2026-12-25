import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// Round 3 UX review, desktop items: R3U-13 (sign-in scrolls), R3U-17 (Now Playing scrolls), R3U-18 (keyboard),
// R3U-19 (screen reader), R3U-26 (Theme.error, sidebar, notices), R3U-29 (cover decode size).
TestCase {
    id: tc
    name: "DesktopR3U"
    when: windowShown

    Component { id: deskC; MockMain {} }

    function desk(w, h) {
        var a = createTemporaryObject(deskC, null)
        verify(a, "desktop app")
        a.width = w || 1100; a.height = h || 700
        a.requestActivate()
        a.contentItem.forceActiveFocus()
        return a
    }
    function walkAll(item, fn, seen) {
        seen = seen || []
        if (seen.indexOf(item) >= 0) return
        seen.push(item)
        fn(item)
        var kids = item.data || []
        for (var i = 0; i < kids.length; ++i) if (kids[i]) walkAll(kids[i], fn, seen)
        if (item.contentItem) walkAll(item.contentItem, fn, seen)
    }
    function byObject(root, name) {
        var r = null
        walkAll(root, function (it) { if (!r && it.objectName === name) r = it })
        return r
    }
    function pred(root, fn) {
        var r = null
        walkAll(root, function (it) { if (!r && it.children !== undefined && fn(it)) r = it })
        return r
    }

    // ---------------------------------------------------------------- R3U-13
    function test_signin_scrolls_and_waiting_state_shows_one_message() {
        var a = desk(1100, 500), s = a.session
        s.loggedIn = false
        var l = a.loginPage
        var sc = byObject(l, "loginScroller")
        verify(sc, "the form is in a Flickable")
        s.gatewayRequestAccess("https://oriel.example.com")
        s.remoteAccessBlocked = true
        s.error = "This server needs the owner's approval before you can sign in."
        wait(30)
        compare(l.gwWaiting, true)
        var banner = pred(l, function (x) { return x.suppress !== undefined && x.openRequested !== undefined })
        verify(banner)
        compare(banner.visible, false, "banner hidden while the request waits")
        var err = pred(l, function (x) { return x.Accessible && x.Accessible.role === Accessible.AlertMessage && x.Accessible.name === s.error })
        verify(!err || !err.visible, "approval error hidden while the request waits")
        // the sign-in button is reachable by scrolling
        verify(sc.contentHeight > 0)
        sc.contentY = Math.max(0, sc.contentHeight - sc.height)
        var signIn = pred(l, function (x) { return x.text === "Sign In" && x.clicked !== undefined })
        verify(signIn)
        var bottom = signIn.mapToItem(sc, 0, signIn.height).y
        verify(bottom <= sc.height + 1, "Sign In is on screen after scrolling: " + bottom + " vs " + sc.height)
        s.remoteAccessBlocked = false; s.error = ""
    }

    // ---------------------------------------------------------------- R3U-17
    function test_now_playing_scrolls_in_a_short_window() {
        var a = desk(1100, 480)
        a.navigate("nowplaying")
        wait(30)
        var sc = byObject(a.contentItem, "nowPlayingLeftScroll")
        verify(sc, "left column is a Flickable")
        verify(sc.visible)
        verify(sc.height <= a.height, "fits the window")
        verify(sc.contentHeight > 0)
        a.width = 700; a.height = 480
        wait(30)
        var top = byObject(a.contentItem, "nowPlayingTopScroll")
        verify(top, "compact header is a Flickable")
        verify(top.height <= a.height * 0.5 + 1, "header takes at most half the window")
    }

    // ---------------------------------------------------------------- R3U-18
    function test_ctrl_b_on_reader_page_bookmarks_the_page() {
        var a = desk(1100, 700)
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        var before = a.reader.bookmarks.length
        var marks = a.player.bookmarks.count
        keyClick(Qt.Key_B, Qt.ControlModifier)
        compare(a.reader.bookmarks.length, before + 1, "page bookmark added")
        compare(a.player.bookmarks.count, marks, "no audio bookmark on the reader page")
    }

    function test_ctrl_b_elsewhere_still_adds_audio_bookmark() {
        var a = desk(1100, 700)
        a.navigate("nowplaying")
        var marks = a.player.bookmarks.count
        keyClick(Qt.Key_B, Qt.ControlModifier)
        compare(a.player.bookmarks.count, marks + 1)
    }

    function test_chapter_popup_is_usable_from_the_keyboard() {
        var a = desk(1100, 700)
        var pop = null      // a Popup is not an Item: pred() would skip it
        walkAll(a.contentItem, function (x) { if (!pop && x.closePolicy !== undefined && x.player !== undefined && x.modal === false && x.width === 340) pop = x })
        verify(pop, "chapter popup")
        pop.open()
        tryVerify(function () { return pop.opened })
        var list = pred(pop.contentItem, function (x) { return x.keyNavigationEnabled !== undefined && x.count > 0 })
        verify(list, "chapter list")
        verify(list.activeFocus, "the list has focus when the popup opens")
        var idx = list.currentIndex
        wait(100)      // the popup takes focus on its first frame
        keyClick(Qt.Key_Down)
        compare(list.currentIndex, Math.min(idx + 1, list.count - 1))
        keyClick(Qt.Key_Return)
        tryVerify(function () { return !pop.opened })
        compare(a.player.chapterIndex, Math.min(idx + 1, list.count - 1), "Return seeks to the chosen chapter")
    }

    function test_chapter_list_cursor_is_drawn_when_focused() {
        var a = desk(1100, 700)
        a.navigate("nowplaying")
        wait(30)
        var list = pred(a.contentItem, function (x) { return x.keyNavigationEnabled !== undefined && x.touch !== undefined && x.visible && x.count > 0 })
        verify(list, "chapter list")
        list.forceActiveFocus()
        list.currentIndex = Math.min(list.player.chapterIndex + 2, list.count - 1)
        wait(30)
        var found = false
        walkAll(list.contentItem, function (it) { if (it.cursor === true) found = true })
        verify(found, "a row draws the keyboard cursor")
    }

    function test_space_on_open_now_playing_does_not_toggle_play() {
        var a = desk(1100, 700)
        var info = pred(a.contentItem, function (x) { return x.takesSpace === true && x.activated !== undefined })
        verify(info, "transport info")
        info.forceActiveFocus()
        var was = a.player.playing
        keyClick(Qt.Key_Space)
        compare(a.player.playing, was, "Space activated the element instead of toggling playback")
    }

    // ---------------------------------------------------------------- R3U-19
    function test_desktop_reader_page_text_is_in_the_accessible_name() {
        var a = desk(1100, 700)
        a.reader.available = true
        a.page = "reader"
        tryVerify(function () { return a.reader.isOpen })
        var stage = pred(a.contentItem, function (x) { return x.speakPage !== undefined && x.visible })
        verify(stage, "reader stage")
        compare(stage.speakPage, true)
        verify(stage.Accessible.name.indexOf(a.reader.pageText.substring(0, 20)) >= 0, "page text is spoken: " + stage.Accessible.name)
    }

    // ---------------------------------------------------------------- R3U-26
    function test_theme_has_error_and_no_danger() {
        compare(Theme.danger, undefined)
        verify(Theme.error.a === 1)
    }

    function test_sidebar_list_scrolls_instead_of_overlapping_in_a_short_window() {
        var a = desk(900, 420)
        var list = pred(a.sidebar, function (x) { return x.keyNavigationEnabled !== undefined && x.model !== undefined && x.count === 6 })
        verify(list)
        verify(list.clip)
        compare(list.interactive, list.contentHeight > list.height)
    }

    function test_two_notices_do_not_share_one_spot() {
        var a = desk(1100, 700)
        a.undoNotice.show("Undone", "Undo", function () {})
        a.player.notice = "Position updated from Phone"
        wait(30)
        var bar = null
        walkAll(a.Overlay.overlay, function (it) { if (!bar && it.visible && it.children !== undefined && it.z === 100) bar = it })
        verify(bar, "position notice")
        verify(bar.y + bar.height <= a.undoNotice.y, "position notice sits above the Undo notice")
        a.player.notice = ""
    }

    // ---------------------------------------------------------------- R3U-29
    function test_desktop_cover_decodes_at_the_shown_size() {
        var a = desk(1100, 700)
        var found = 0
        walkAll(a.contentItem, function (it) {
            if (it.decodeWidth !== undefined && it.wantPx !== undefined && it.visible && it.width > 0) {
                found++
                verify(it.decodeWidth > 0 && it.decodeWidth <= 1600, "decodeWidth set: " + it.decodeWidth)
                verify(it.decodeWidth >= it.width, "not smaller than the item")
            }
        })
        verify(found > 0, "covers on screen")
        var cv = pred(a.contentItem, function (x) { return x.requestSource !== undefined })
        cv.source = "http://srv/api/items/abc/cover"
        verify(cv.requestSource.toString().indexOf("width=") > 0, "width= requested on the desktop: " + cv.requestSource)
    }
}
