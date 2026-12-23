import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/components"

// A click beside the handle of the progress bar must not seek (an accident that loses the listener's place); grabbing the
// handle and dragging does; Settings can turn the click back on. A big jump offers Undo.
TestCase {
    id: tc
    name: "SeekGuard"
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
    Component { id: suC; SeekUndo { player: pl } }

    function init() { pl.positionSec = 600; pl.seeks = []; Theme.tapToSeek = false }
    function cleanup() { Theme.tapToSeek = false }

    function setup() {
        var sc = createTemporaryObject(scC, tc)
        verify(sc)
        waitForRendering(sc)
        return sc
    }
    function slider(sc) { return sc.activeSlider }

    function test_a_click_beside_the_handle_does_not_seek() {
        var sc = setup(), sl = slider(sc)
        var far = sl.mapToItem(tc, sl.width * 0.8, sl.height / 2)
        mouseClick(tc, far.x, far.y)
        compare(pl.seeks.length, 0)
        compare(pl.positionSec, 600)
    }

    function test_dragging_the_handle_seeks_on_release() {
        var sc = setup(), sl = slider(sc)
        var h = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, sl.height / 2)
        mousePress(tc, h.x, h.y)
        verify(sl.pressed)
        mouseMove(tc, h.x + 150, h.y)
        mouseRelease(tc, h.x + 150, h.y)
        compare(pl.seeks.length, 1)
        verify(pl.positionSec > 3000, "moved a long way: " + pl.positionSec)
    }

    function test_the_setting_turns_the_click_back_on() {
        Theme.tapToSeek = true
        var sc = setup(), sl = slider(sc)
        var far = sl.mapToItem(tc, sl.width * 0.8, sl.height / 2)
        mouseClick(tc, far.x, far.y)
        compare(pl.seeks.length, 1)
        verify(pl.positionSec > 20000)
    }

    function test_a_big_jump_offers_undo_and_undo_goes_back_without_asking_again() {
        var shown = []
        var su = createTemporaryObject(suC, tc, { notify: function (t, a, cb) { shown.push({ t: t, a: a, cb: cb }) } })
        pl.positionSec = 601; pl.positionChanged(); pl.positionSec = 602; pl.positionChanged()   // normal playback
        pl.seek(20000)
        compare(shown.length, 1)
        compare(shown[0].a, "Undo")
        verify(shown[0].t.indexOf("0:10:02") >= 0 || shown[0].t.indexOf("10:02") >= 0, shown[0].t)
        shown[0].cb()
        compare(pl.positionSec, 602)
        compare(shown.length, 1, "the undo itself is not a jump to undo")
    }

    function test_a_skip_button_sized_seek_is_quiet() {
        var shown = []
        var su = createTemporaryObject(suC, tc, { notify: function (t, a, cb) { shown.push(t) } })
        pl.skip(30); pl.skip(-30); pl.skip(60)
        compare(shown.length, 0)
    }
}
