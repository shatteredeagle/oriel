import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// Round 3 UX review, phone items: R3U-5 (primary buttons), R3U-19 (reader accessibility actions), R3U-20 (font scale,
// Reduce motion, top inset), R3U-21 (chips keep their selected look).
TestCase {
    id: tc
    name: "MobileR3U"
    when: windowShown

    Component { id: appC; MockMobileMain {} }
    Component {
        id: chipsC
        ApplicationWindow {
            id: host
            property int sel: 0
            visible: true
            width: 300; height: 60
            RowLayout {
                anchors.fill: parent
                NpChip { objectName: "c0"; Layout.fillWidth: true; text: "A"; checkable: true; checked: host.sel === 0; onClicked: host.sel = 0 }
                NpChip { objectName: "c1"; Layout.fillWidth: true; text: "B"; checkable: true; checked: host.sel === 1; onClicked: host.sel = 1 }
            }
        }
    }

    function app(w, h) {
        var a = createTemporaryObject(appC, null)
        verify(a, "mobile app created")
        a.width = w || 360; a.height = h || 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        return a
    }
    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.objectName === name }) }

    // ---------------------------------------------------------------- R3U-21
    function test_tapping_the_selected_chip_keeps_it_selected() {
        var h = createTemporaryObject(chipsC, null)
        waitForRendering(h.contentItem)
        var c0 = byName(h.contentItem, "c0"), c1 = byName(h.contentItem, "c1")
        compare(c0.checked, true)
        mouseClick(c0)
        compare(c0.checked, true, "tapping the selected chip again keeps it selected")
        compare(h.sel, 0)
        mouseClick(c1)
        compare(h.sel, 1)
        compare(c1.checked, true)
        compare(c0.checked, false)
        mouseClick(c1)
        compare(c1.checked, true)
    }

    // ---------------------------------------------------------------- server marker preference
    function test_server_marker_row_drives_theme() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var sw = null
        tryVerify(function () { sw = byName(st, "serverMarkerSwitch"); return sw !== null })
        compare(Theme.showServerMarker, true, "on by default")
        sw.flipped(false)
        compare(a.prefs.showServerMarker, false)
        tryCompare(Theme, "showServerMarker", false)
        a.prefs.showServerMarker = true
        tryCompare(Theme, "showServerMarker", true)
    }

    // ---------------------------------------------------------------- R3U-20
    function test_reduce_motion_row_drives_theme() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var sw = null
        tryVerify(function () { sw = byName(st, "reduceMotionSwitch"); return sw !== null })
        compare(Theme.reduceMotion, false)
        compare(Theme.ms(180), 180)
        sw.flipped(true)
        compare(a.prefs.reduceMotion, true)
        tryCompare(Theme, "reduceMotion", true)
        compare(Theme.ms(180), 0, "animations skipped")
        a.prefs.reduceMotion = false
        tryCompare(Theme, "reduceMotion", false)
    }

    function test_grid_cell_grows_with_the_system_font_size() {
        var a = app()
        a.selectTab(1)
        var page = null
        tryVerify(function () { page = walk(a.contentItem, function (it) { return it.grid !== undefined && it.viewMode !== undefined }); return page !== null })
        var grid = page.grid
        verify(grid, "grid")
        var textAt1 = grid.cellHeight - grid.coverSize
        a.fontScale = 2.0
        tryCompare(Theme, "fontScale", 2.0)
        var textAt2 = grid.cellHeight - grid.coverSize
        verify(textAt2 > textAt1 * 1.6, "text area follows the font: " + textAt1 + " -> " + textAt2)
        a.fontScale = 1.0
        tryCompare(Theme, "fontScale", 1.0)
    }

    function test_top_inset_is_applied_once_with_and_without_the_banner() {
        var a = app()
        a.insetsOverride = { top: 47, bottom: 0, left: 0, right: 0 }
        tryCompare(Theme, "safeTop", 47)
        compare(Theme.contentTop, 47, "no banner: pages take the status bar inset")
        a.session.remoteAccessBlocked = true
        tryCompare(Theme, "bannerTakesTopInset", true)
        compare(Theme.contentTop, 0, "banner showing: it took the inset, the page does not add it again")
        a.session.remoteAccessBlocked = false
        tryCompare(Theme, "bannerTakesTopInset", false)
        compare(Theme.contentTop, 47)
        a.selectTab(1)
        var bar = null
        tryVerify(function () { bar = walk(a.contentItem, function (it) { return it.visible && it.Accessible && it.Accessible.name === "Library toolbar" }); return bar !== null })
        tryVerify(function () { return bar.height >= 56 + 47 }, 2000, "library top bar includes the inset: " + bar.height)
        var btn = walk(bar, function (it) { return it.visible && it.glyph !== undefined })
        if (btn) verify(btn.mapToItem(bar, 0, 0).y >= 47, "buttons start below the status bar")
    }

    // ---------------------------------------------------------------- R3U-19
    function test_phone_reader_has_screen_reader_actions_while_the_toolbar_is_hidden() {
        var a = app()
        a.reader.available = true
        a.openReader(false)
        tryVerify(function () { return a.readerOpen && a.reader.isOpen })
        var page = byName(a.contentItem, "readerPage")
        verify(page)
        page.autoHideMs = 0
        var acts = byName(page, "readerA11yActions")
        verify(acts, "accessibility actions exist")
        var names = []
        walk(acts, function (it) { if (it.Accessible && it.Accessible.role === Accessible.Button) names.push(it.Accessible.name); return false })
        compare(names.length, 3)
        verify(names.indexOf("Show the reading toolbar") >= 0 && names.indexOf("Next page") >= 0 && names.indexOf("Previous page") >= 0)
    }

    function test_browse_by_group_is_not_a_radio_button() {
        var a = app()
        a.selectTab(1)
        var g = null
        tryVerify(function () { g = walk(a.contentItem, function (it) { return it.Accessible && it.Accessible.name === "Browse by" }); return g !== null })
        verify(g.Accessible.role !== Accessible.RadioButton, "the container is not a radio button")
    }
}
