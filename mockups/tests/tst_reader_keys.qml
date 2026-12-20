import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// Desktop reader: keyboard control, layout modes in the display popover, the shortcut list, the page-turn setting and the
// wheel in scroll mode. Against the mock reader (the engine's own behaviour is in tests/reader/tst_modes.cpp): what is
// checked here is which reader call each key and control makes, and when the keys stay quiet.
TestCase {
    id: tc
    name: "ReaderKeys"
    when: windowShown

    Component { id: deskC; MockMain {} }

    function desk(ebookOnly) {
        var a = createTemporaryObject(deskC, null)
        verify(a, "desktop app")
        a.width = 1100; a.height = 700
        a.requestActivate()
        a.contentItem.forceActiveFocus()
        if (ebookOnly) {
            var id = a.library.get(0).bookId
            a.library.ebookOnlyIds = [id]
            a.openBook(id)
            tryVerify(function () { return a.reader.isOpen })
            compare(a.reader.ebookOnly, true)
        } else {
            a.reader.available = true
            a.page = "reader"
            tryVerify(function () { return a.reader.isOpen })
        }
        tryVerify(function () { return a.reader.viewport[0] > 100 })
        a.reader.moves = []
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
    function view(a) {
        var v = null
        walkAll(a.contentItem, function (it) { if (!v && it.objectName === "readerView") v = it })
        verify(v, "reader view")
        return v
    }
    function byName(root, name) {
        var r = null
        walkAll(root, function (it) { if (!r && it.children !== undefined && it.Accessible && it.Accessible.name === name && it.visible) r = it })
        return r
    }
    function byObject(root, name) {
        var r = null
        walkAll(root, function (it) { if (!r && it.objectName === name) r = it })
        return r
    }
    function btn(root, text) {
        var r = null
        walkAll(root, function (it) { if (!r && it.text === text && it.clicked !== undefined && it.visible) r = it })
        return r
    }

    function test_page_keys_paged() {
        var a = desk(false)
        a.reader.following = false
        compare(a.reader.page, 0)
        keyClick(Qt.Key_Right); compare(a.reader.page, 1)
        keyClick(Qt.Key_PageDown); compare(a.reader.page, 2)
        keyClick(Qt.Key_Left); compare(a.reader.page, 1)
        keyClick(Qt.Key_PageUp); compare(a.reader.page, 0)
        keyClick(Qt.Key_Down); compare(a.reader.page, 1)           // paged: Up and Down turn pages too
        keyClick(Qt.Key_Up); compare(a.reader.page, 0)
        compare(a.reader.moves.length, 0)
    }

    function test_space_pages_a_plain_ebook_but_plays_an_audiobook() {
        var a = desk(true)
        keyClick(Qt.Key_Space); compare(a.reader.page, 1)
        keyClick(Qt.Key_Space); compare(a.reader.page, 2)
        keyClick(Qt.Key_Space, Qt.ShiftModifier); compare(a.reader.page, 1)
    }

    function test_space_stays_play_pause_in_read_along() {
        var b = desk(false)                                         // read-along: the pages follow the audio
        b.reader.following = false
        var playing = b.player.playing
        keyClick(Qt.Key_Space)
        compare(b.reader.page, 0)
        compare(b.player.playing, !playing)
    }

    function test_home_end_and_chapter_keys() {
        var a = desk(true)
        keyClick(Qt.Key_Home);                          compare(a.reader.moves.pop(), "chapterStart")
        keyClick(Qt.Key_End);                           compare(a.reader.moves.pop(), "chapterEnd")
        keyClick(Qt.Key_Home, Qt.ControlModifier);      compare(a.reader.moves.pop(), "bookStart")
        keyClick(Qt.Key_End, Qt.ControlModifier);       compare(a.reader.moves.pop(), "bookEnd")
        a.reader.moves = []
        keyClick(Qt.Key_Right, Qt.ControlModifier);     compare(a.reader.moves[0], "nextChapter")
        keyClick(Qt.Key_Left, Qt.ControlModifier);      compare(a.reader.moves[1], "prevChapter")
        keyClick(Qt.Key_BracketRight);                  compare(a.reader.moves[2], "nextChapter")
        keyClick(Qt.Key_BracketLeft);                   compare(a.reader.moves[3], "prevChapter")
        compare(a.reader.moves.length, 4)
    }

    function test_audiobook_keeps_its_own_chapter_keys() {
        var a = desk(false)
        keyClick(Qt.Key_Right, Qt.ControlModifier)                  // the player skips; the reader does not move chapters
        compare(a.reader.moves.length, 0)
    }

    function test_scroll_mode_keys_and_wheel() {
        var a = desk(true)
        var v = view(a)
        a.reader.layoutMode = "scroll"
        compare(a.reader.effectiveMode, "scroll")
        keyClick(Qt.Key_Down);  compare(a.reader.moves.pop(), "scrollLines:3")
        keyClick(Qt.Key_Up);    compare(a.reader.moves.pop(), "scrollLines:-3")
        a.reader.moves = []
        keyClick(Qt.Key_PageDown); compare(a.reader.page, 1)       // a screenful is the reader's nextPage in this mode
        // the wheel scrolls (a notch is about three lines); a click on the text does nothing
        var st = v.stage
        a.reader.moves = []
        mouseWheel(st, 100, 100, 0, -120)
        verify(a.reader.moves.length > 0 && a.reader.moves[0].indexOf("scrollBy:") === 0, "wheel: " + a.reader.moves)
        verify(parseFloat(a.reader.moves[0].split(":")[1]) > 0)
        mouseWheel(st, 100, 100, 0, 120)
        verify(parseFloat(a.reader.moves[a.reader.moves.length - 1].split(":")[1]) < 0)
        var p = a.reader.page
        v.pageTapped(600, 30, 1)
        wait(300)
        compare(a.reader.page, p)
        // the scroll bar is there in this mode and drags the position
        var bar = byName(v, "Position in the chapter")
        verify(bar && bar.visible, "scroll bar")
        a.reader.moves = []
        mouseDrag(bar, bar.width / 2, 8, 0, 60)                    // grab the handle and pull it down
        verify(a.reader.moves.length > 0 && a.reader.moves[a.reader.moves.length - 1].indexOf("scrollToFraction:") === 0, "bar: " + a.reader.moves)
        a.reader.layoutMode = "paged"
        compare(byName(v, "Position in the chapter"), null)
    }

    function test_paged_wheel_still_turns_pages() {
        var a = desk(true)
        var st = view(a).stage
        mouseWheel(st, 100, 100, 0, -120)
        compare(a.reader.page, 1)
        mouseWheel(st, 100, 100, 0, 120)
        compare(a.reader.page, 0)
    }

    function test_keys_are_quiet_while_typing_or_in_a_popup() {
        var a = desk(true)
        var v = view(a)
        btn(v, "Search").clicked()
        compare(v.searchOpen, true)
        verify(v.typing, "the search field has the focus")
        keyClick(Qt.Key_PageDown); keyClick(Qt.Key_Down); keyClick(Qt.Key_Home); keyClick(Qt.Key_End)
        keyClick(Qt.Key_Home, Qt.ControlModifier); keyClick(Qt.Key_BracketRight)
        keyClick(Qt.Key_Space)
        compare(a.reader.page, 0)
        compare(a.reader.moves.length, 0)
        v.closeSearch()
        a.contentItem.forceActiveFocus()
        keyClick(Qt.Key_PageDown); compare(a.reader.page, 1)       // and they work again
        // a popup open: the list in it has the arrow keys
        btn(v, "Contents").clicked()
        wait(50)
        verify(v.popupOpen)
        keyClick(Qt.Key_Down); keyClick(Qt.Key_End)
        compare(a.reader.page, 1)
        compare(a.reader.moves.length, 0)
        keyClick(Qt.Key_Escape)
        tryVerify(function () { return !v.popupOpen })
        compare(a.page, "reader")                                  // Escape closed the popup, not the reader
    }

    function test_shortcut_list() {
        var a = desk(true)
        var v = view(a)
        verify(v.shortcutList.length >= 10)
        var needs = ["Space", "Home", "Ctrl+Home", "Ctrl+Left", "Up, Down", "Page Up"]
        for (var i = 0; i < needs.length; ++i) {
            var found = false
            for (var j = 0; j < v.shortcutList.length; ++j) if (v.shortcutList[j].keys.indexOf(needs[i]) >= 0) found = true
            verify(found, needs[i] + " is listed")
        }
        verify(!byName(v, "Shortcut list"), "closed at first")
        keyClick(Qt.Key_F1)
        var list = null
        tryVerify(function () { list = byName(v, "Shortcut list"); return list !== null })
        verify(list.count >= 10)
        keyClick(Qt.Key_Escape)
        tryVerify(function () { return !byName(v, "Shortcut list") })
        // reachable from the display options too
        btn(v, "Aa").clicked()
        var kb = byName(v, "Show the keyboard shortcuts")
        verify(kb, "button in the display options")
        kb.clicked()
        tryVerify(function () { return byName(v, "Shortcut list") !== null })
        btn(v, "Close").clicked()
    }

    function test_layout_and_animation_controls() {
        var a = desk(true)
        var v = view(a)
        compare(a.reader.layoutMode, "paged")
        compare(a.reader.pageTurnAnimation, "none")
        btn(v, "Aa").clicked()
        var scroll = byObject(v, "mode_scroll"), spread = byObject(v, "mode_spread"), paged = byObject(v, "mode_paged")
        verify(scroll && spread && paged)
        verify(scroll.Accessible.name.length > 0 && spread.Accessible.name.length > 0 && paged.Accessible.name.length > 0)
        verify(byObject(v, "anim_slide").visible, "page turn choices in a paged mode")
        scroll.clicked()
        compare(a.reader.layoutMode, "scroll")
        verify(!byObject(v, "anim_slide").visible, "no page-turn choice while scrolling")
        spread.clicked()
        compare(a.reader.layoutMode, "spread")
        a.width = 1400                                               // the sidebar takes its share: two pages need a wide window
        tryCompare(a.reader, "effectiveMode", "spread")              // the window is wide enough: the page area gets room for two
        verify(v.stage.width > 720, "the page area is wider for two pages: " + v.stage.width)
        a.width = 700                                                // narrow: one page, the page area is a normal column
        tryCompare(a.reader, "effectiveMode", "paged")
        verify(v.stage.width <= 720)
        byObject(v, "anim_fade").clicked()
        compare(a.reader.pageTurnAnimation, "fade")
        byObject(v, "anim_slide").clicked()
        compare(a.reader.pageTurnAnimation, "slide")
    }

    function test_right_to_left_book_mirrors_the_arrow_keys() {
        var a = desk(true)
        a.reader.rtl = true
        a.reader.nextPage()
        compare(a.reader.page, 1)
        keyClick(Qt.Key_Left); compare(a.reader.page, 2)              // Left is forward in an RTL book
        keyClick(Qt.Key_Right); compare(a.reader.page, 1)
        keyClick(Qt.Key_PageDown); compare(a.reader.page, 2)          // the page keys keep their meaning
        keyClick(Qt.Key_PageUp); compare(a.reader.page, 1)
        a.reader.moves = []
        keyClick(Qt.Key_Left, Qt.ControlModifier);  compare(a.reader.moves[0], "nextChapter")
        keyClick(Qt.Key_Right, Qt.ControlModifier); compare(a.reader.moves[1], "prevChapter")
        a.reader.layoutMode = "scroll"; a.reader.modesEnabled = true  // scrolling has no page sides: not mirrored
        tryCompare(a.reader, "effectiveMode", "scroll")
        var before = a.reader.page
        keyClick(Qt.Key_Right)
        verify(a.reader.page > before, "Right still goes forward while scrolling")
        a.reader.rtl = false
        a.reader.layoutMode = "paged"
        tryCompare(a.reader, "effectiveMode", "paged")
        var p = a.reader.page
        keyClick(Qt.Key_Left); compare(a.reader.page, Math.max(0, p - 1))   // left to right again
    }

    function test_right_to_left_taps_and_swipes_are_mirrored() {
        var a = desk(true)
        var st = view(a).stage
        a.reader.rtl = true
        compare(st.rtl, true)
        a.reader.nextPage()
        var p = a.reader.page
        st.zoneTap(st.width * 0.1)            // the left edge goes forward
        compare(a.reader.page, p + 1)
        st.zoneTap(st.width * 0.9)            // the right edge goes back
        compare(a.reader.page, p)
        st.swipedLeft(); compare(a.reader.page, p - 1)               // a swipe to the left goes back in an RTL book
        a.reader.rtl = false
        compare(st.rtl, false)
        var q = a.reader.page
        st.swipedLeft(); compare(a.reader.page, q + 1)
    }

    function test_reduce_motion_turns_the_animation_off() {
        var a = desk(true)
        var st = view(a).stage
        a.reader.nextPage()                      // the first turn only sets where the stage is
        a.reader.pageTurnAnimation = "slide"
        a.reader.nextPage()
        verify(st.animating, "runs")
        tryVerify(function () { return !st.animating })
        a.prefs.reduceMotion = true
        compare(Theme.reduceMotion, true)
        a.reader.nextPage()
        compare(st.animating, false)
        a.reader.pageTurnAnimation = "fade"
        a.reader.prevPage()
        compare(st.animating, false)
        compare(Theme.ms(180), 0)
        a.prefs.reduceMotion = false
        compare(Theme.reduceMotion, false)
        compare(Theme.ms(180), 180)
        a.reader.nextPage()
        verify(st.animating, "runs again")
        tryVerify(function () { return !st.animating })
    }

    function test_a_new_turn_cancels_a_running_animation() {
        var a = desk(true)
        var st = view(a).stage
        a.reader.nextPage()
        a.reader.pageTurnAnimation = "slide"
        a.reader.nextPage()
        verify(st.animating)
        a.reader.prevPage()                      // a key held down: no second animation, the page just shows
        compare(st.animating, false)
        compare(st.image.opacity, 1)
        compare(a.reader.page, 1)
    }

    function test_start_chapters_on_a_right_page_option() {
        var a = desk(true)
        var v = view(a)
        btn(v, "Aa").clicked()
        a.reader.modesEnabled = true
        a.reader.layoutMode = "paged"
        verify(!byObject(v, "startRightBox").visible, "only with two pages chosen")
        byObject(v, "mode_spread").clicked()
        var box = byObject(v, "startRightBox")
        verify(box.visible)
        verify(box.Accessible.name.length > 0)
        compare(box.checked, false)
        box.toggle(); box.toggled()
        compare(a.reader.startChaptersOnRight, true)
    }

    function test_settings_has_a_reduce_motion_toggle() {
        var a = desk(true)
        a.navigate("settings")
        waitForRendering(a.contentItem, 3000)
        var cb = byObject(a.contentItem, "reduceMotionSwitch")
        verify(cb, "the Accessibility checkbox")
        verify(cb.Accessible.name.length > 0)
        compare(cb.checked, false)
        cb.toggle(); cb.toggled()
        compare(a.prefs.reduceMotion, true)
        compare(Theme.reduceMotion, true)
        cb.toggle(); cb.toggled()
        compare(Theme.reduceMotion, false)
    }

    function test_page_turn_animation_runs_only_when_asked() {
        var a = desk(true)
        var st = view(a).stage
        a.reader.nextPage()
        compare(st.animating, false)                                 // default: none
        a.reader.pageTurnAnimation = "slide"
        a.reader.nextPage()
        verify(st.animating, "slide runs")
        tryVerify(function () { return !st.animating })
        compare(st.image.opacity, 1)
        a.reader.pageTurnAnimation = "fade"
        a.reader.prevPage()
        verify(st.animating, "fade runs")
        tryVerify(function () { return !st.animating })
        compare(st.image.opacity, 1)
        a.reader.layoutMode = "scroll"                               // no animation while scrolling
        a.reader.nextPage()
        compare(st.animating, false)
    }
}
