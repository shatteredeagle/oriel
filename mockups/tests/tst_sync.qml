import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// Sync now on the desktop (docs/sync.md): the Settings control, its states (idle, syncing, synced, error with Retry), no layout
// jump between them, accessible names, and Ctrl+R (StandardKey.Refresh) from anywhere. Against MockSync; the real object's
// behaviour is in tests/app/tst_core_sync.cpp.
TestCase {
    id: tc
    name: "SyncNow"
    when: windowShown

    Component { id: deskC; MockMain {} }

    function desk() {
        var a = createTemporaryObject(deskC, null)
        verify(a, "desktop app")
        a.width = 1000; a.height = 700
        a.requestActivate()
        a.contentItem.forceActiveFocus()
        return a
    }
    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.objectName === name }) }

    function settings(a) {
        a.navigate("settings")
        tryVerify(function () { return byName(a.contentItem, "syncNowButton") !== null && byName(a.contentItem, "syncNowButton").visible })
        return byName(a.contentItem, "syncNowButton")
    }

    function test_button_syncs_and_shows_the_states() {
        var a = desk(), b = settings(a)
        var status = byName(a.contentItem, "syncStatus"), retry = byName(a.contentItem, "syncRetryButton")
        compare(b.enabled, true)
        compare(retry.visible, false)
        verify(b.Accessible.name.length > 0)
        verify(status.Accessible.name === status.text)
        b.clicked()
        compare(a.sync.calls, 1)
        tryCompare(status, "text", "Syncing…")
        compare(b.enabled, false, "no second pass while one runs")
        a.sync.finish(true)
        tryVerify(function () { return status.text.indexOf("Synced just now") === 0 })
        compare(b.enabled, true)
        // an error shows its text and a Retry that runs another pass
        b.clicked()
        a.sync.finish(false, "Server unreachable")
        tryVerify(function () { return status.text === "Sync failed: Server unreachable" })
        compare(retry.visible, true)
        verify(retry.Accessible.name.length > 0)
        retry.clicked()
        compare(a.sync.calls, 3)
        compare(a.sync.state, "syncing")
        compare(retry.visible, false)
    }

    function test_no_layout_jump_between_states() {
        var a = desk(), b = settings(a)
        var status = byName(a.contentItem, "syncStatus")
        var h = status.height, y = status.y, by = b.mapToItem(null, 0, 0).y
        var other = byName(a.contentItem, "continueSwitch")
        var oy = other ? other.mapToItem(null, 0, 0).y : 0
        function same(tag) {
            compare(status.height, h, tag + ": status height")
            compare(b.mapToItem(null, 0, 0).y, by, tag + ": button y")
            if (other) compare(other.mapToItem(null, 0, 0).y, oy, tag + ": the rows below stay put")
        }
        b.clicked();                        same("syncing")
        a.sync.finish(true);                same("synced")
        b.clicked(); a.sync.finish(false, "A rather long error message that wraps over the whole width of the settings column when the server answers badly, again and again")
        same("error")
    }

    function test_ctrl_r_syncs_from_any_page_and_reports_off_settings() {
        var a = desk()
        a.navigate("library")
        keyClick(Qt.Key_R, Qt.ControlModifier)
        tryCompare(a.sync, "calls", 1)
        compare(a.sync.state, "syncing")
        keyClick(Qt.Key_R, Qt.ControlModifier)
        wait(50)
        compare(a.sync.calls, 1, "ignored while syncing")
        a.sync.finish(true)
        tryCompare(a.undoNotice, "visible", true)
        verify(a.undoNotice.text.indexOf("Synced just now") === 0)
        a.sync.finish(true)
        a.undoNotice.dismiss()
        keyClick(Qt.Key_R, Qt.ControlModifier)
        tryCompare(a.sync, "calls", 2)
        a.sync.finish(false, "Server unreachable")
        tryVerify(function () { return a.undoNotice.visible && a.undoNotice.text === "Sync failed: Server unreachable" })
    }

    function test_ctrl_r_on_settings_shows_no_notice() {
        var a = desk(), b = settings(a)
        a.undoNotice.dismiss()
        keyClick(Qt.Key_R, Qt.ControlModifier)
        tryCompare(a.sync, "calls", 1)
        a.sync.finish(true)
        wait(100)
        compare(a.undoNotice.visible, false)
    }

    function test_shortcut_is_listed() {
        var a = desk(); settings(a)
        verify(walk(a.contentItem, function (it) { return it.Accessible && it.Accessible.name && it.Accessible.name.indexOf("Sync now") === 0 && it.Accessible.name.indexOf("Ctrl+R") > 0 }) !== null)
    }
}
