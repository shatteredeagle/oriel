import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"
import "../../qml/components/Fmt.js" as Fmt

// The server marker on the progress bar (docs/sync.md): hidden while the player says -1, drawn where the server holds the book
// otherwise, one tap / click jumps there (a normal seek, so Undo is offered), the accessible label says where and from which
// device, and it never leaves the track (a chapter scale on the phone clamps it to the near edge). Against MockPlayer; the
// rule for when the core shows it is tests/audio/tst_player.cpp and tests/app/tst_core_sync.cpp.
TestCase {
    id: tc
    name: "ServerMarker"
    when: windowShown
    visible: true
    width: 700; height: 300

    Component { id: libC; MockLibrary {} }
    Component { id: playerC; MockPlayer {} }
    Component { id: scrubC; Scrubber { width: 600 } }
    Component { id: deskC; MockMain {} }

    Component { id: prefsC; Prefs {} }
    function init() { Theme.showServerMarker = true }
    function cleanup() { Theme.showServerMarker = true }

    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function marker(root) { return walk(root, function (it) { return it.objectName === "serverMarker" && it.parent && it.parent.visible }) }
    function rig(touch, chapterScale) {
        var lib = createTemporaryObject(libC, tc)
        var p = createTemporaryObject(playerC, tc, { library: lib })
        p.loadBook(lib.get(0).bookId !== undefined ? lib.get(0).bookId : lib.get(0).id)
        verify(p.hasBook, "a book is loaded")
        p.seek(p.durationSec * 0.5)
        var s = createTemporaryObject(scrubC, tc, { player: p, touch: touch, chapterScale: chapterScale })
        verify(p && s)
        waitForRendering(s)
        return { p: p, s: s }
    }

    function test_hidden_while_unknown_or_equal() {
        var r = rig(false, false), m = marker(r.s)
        verify(m, "the scrubber has a marker")
        compare(m.visible, false)
        r.p.serverPositionSec = 5000
        compare(m.visible, true)
        r.p.serverPositionSec = -1
        compare(m.visible, false)
    }

    function test_hidden_without_a_book() {
        var r = rig(false, false), m = marker(r.s)
        r.p.serverPositionSec = 5000
        r.p.hasBook = false
        compare(m.visible, false)
    }

    function test_desktop_click_jumps_there_and_it_sits_at_the_right_place() {
        var r = rig(false, false), m = marker(r.s)
        var sec = Math.round(r.p.durationSec * 0.25)
        r.p.serverPositionSec = sec; r.p.serverDevice = "Phone"
        compare(m.visible, true)
        var sl = r.s.activeSlider
        var span = sl.availableWidth - sl.handle.width
        var expect = sl.leftPadding + sl.handle.width / 2 + span * sec / r.p.durationSec
        verify(Math.abs(m.x + m.width / 2 - expect) < 1.5, "centre " + (m.x + m.width / 2) + " vs " + expect)
        compare(m.label, "Server is at " + Fmt.clock(sec) + " (Phone)")
        var c = m.mapToItem(tc, m.width / 2, m.height / 2)
        mouseClick(tc, c.x, c.y)
        compare(r.p.positionSec, sec)
    }

    function test_label_without_a_device_name() {
        var r = rig(false, false), m = marker(r.s)
        r.p.serverPositionSec = 3725
        compare(m.label, "Server is at " + Fmt.clock(3725))
    }

    function test_keyboard_activates_it() {
        var r = rig(false, false), m = marker(r.s)
        var sec = Math.round(r.p.durationSec * 0.8)
        r.p.serverPositionSec = sec
        m.forceActiveFocus()
        verify(m.activeFocus)
        keyClick(Qt.Key_Space)
        compare(r.p.positionSec, sec)
    }

    function test_phone_tap_jumps_and_chapter_scale_clamps_to_the_edge() {
        var r = rig(true, true), m = marker(r.s), p = r.p
        verify(m)
        var cs = p.chapterStartSec, ce = p.chapterEndSec
        verify(ce > cs && cs > 0 && ce < p.durationSec - 10, "a chapter in the middle of the book")
        var track = r.s.touchSlider
        p.serverPositionSec = p.durationSec - 1           // far past the chapter
        compare(m.visible, true)
        var right = track.leftPadding + 10 + (track.availableWidth - 20)
        verify(Math.abs(m.x + m.width / 2 - right) < 1.5, "on the right edge of the track")
        p.serverPositionSec = 1                           // before the chapter
        verify(Math.abs(m.x + m.width / 2 - (track.leftPadding + 10)) < 1.5, "on the left edge of the track")
        var inside = cs + (ce - cs) * 0.7
        p.serverPositionSec = inside
        var expect = track.leftPadding + 10 + (track.availableWidth - 20) * 0.7
        verify(Math.abs(m.x + m.width / 2 - expect) < 1.5)
        var c = m.mapToItem(tc, m.width / 2, m.height / 2)
        mouseClick(tc, c.x, c.y)
        compare(p.positionSec, inside)
    }

    function test_desktop_transport_bar_has_it() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1000; a.height = 700
        tryVerify(function () { return a.player.hasBook })
        a.player.serverPositionSec = a.player.durationSec * 0.9
        tryVerify(function () { var m = marker(a.contentItem); return m !== null && m.visible })
    }

    // ---- Settings > "Show where the server is on the progress bar" (Prefs.showServerMarker, default on) ----
    function test_the_preference_hides_the_marker_and_shows_it_again() {
        var r = rig(false, false), m = marker(r.s)
        r.p.serverPositionSec = Math.round(r.p.durationSec * 0.25)
        compare(m.visible, true)
        Theme.showServerMarker = false
        compare(m.visible, false)
        compare(m.activeFocus, false)
        Theme.showServerMarker = true
        compare(m.visible, true)
        var t = rig(true, true), mt = marker(t.s)
        t.p.serverPositionSec = Math.round(t.p.durationSec * 0.55)
        compare(mt.visible, true)
        Theme.showServerMarker = false
        compare(mt.visible, false)
    }

    function test_the_preference_defaults_on_and_persists_between_runs() {
        // run.sh points XDG_CONFIG_HOME at a scratch directory, so this never touches real settings
        var saved = Qt.application.organization
        Qt.application.organization = "abp-ui-test-marker"
        var p1 = createTemporaryObject(prefsC, null)
        compare(p1.showServerMarker, true)
        p1.showServerMarker = false
        p1.save(); p1._store.sync()
        var p2 = createTemporaryObject(prefsC, null)
        compare(p2.showServerMarker, false)
        p2.showServerMarker = true
        p2.save(); p2._store.sync()
        var p3 = createTemporaryObject(prefsC, null)
        compare(p3.showServerMarker, true)
        Qt.application.organization = saved
    }

    function test_the_desktop_settings_checkbox_drives_the_marker() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1000; a.height = 700
        tryVerify(function () { return a.player.hasBook })
        a.player.serverPositionSec = a.player.durationSec * 0.9
        a.navigate("settings")
        var cb = null
        tryVerify(function () { cb = walk(a.contentItem, function (it) { return it.objectName === "serverMarkerSwitch" }); return cb !== null })
        verify(cb.Accessible.name.length > 0)
        compare(cb.checked, true)
        var any = function () { return walk(a.contentItem, function (it) { return it.objectName === "serverMarker" && it.parent && it.parent.visible }) }
        tryVerify(function () { var m = any(); return m !== null && m.visible })
        cb.toggle(); cb.toggled()
        compare(a.prefs.showServerMarker, false)
        tryCompare(Theme, "showServerMarker", false)
        compare(any().visible, false)
        cb.toggle(); cb.toggled()
        tryVerify(function () { return any().visible })
    }
}
