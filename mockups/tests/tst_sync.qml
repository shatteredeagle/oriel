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

    function test_toolbar_button_syncs_and_reports() {
        var a = desk()
        a.navigate("library")
        var b = byName(a.contentItem, "toolbarSyncButton")
        if (!b) b = byName(a.header, "toolbarSyncButton")
        verify(b !== null && b.visible, "the toolbar has a sync button")
        verify(b.enabled)
        b.clicked()
        tryCompare(a.sync, "calls", 1)
        tryCompare(b, "enabled", false)           // busy: cannot be pressed twice
        b.clicked()
        wait(50)
        compare(a.sync.calls, 1, "ignored while syncing")
        a.sync.finish(true)
        tryCompare(a.undoNotice, "visible", true)
        verify(a.undoNotice.text.indexOf("Synced just now") === 0)
        tryCompare(b, "enabled", true)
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

    // U9: the desktop sign-out dialog has the same body as the phone and offers "Sync now, then sign out" when changes wait
    function openSignOut(a, pending) {
        a.sync.pendingCount = pending
        settings(a)
        var b = byName(a.contentItem, "signOutButton")
        verify(b)
        b.clicked()
        tryVerify(function () { var x = byName(a.Overlay.overlay, "signOutBody"); return x && x.visible })
        return a
    }
    function dlgFind(a, name) { return byName(a.Overlay.overlay, name) }
    function test_signout_dialog_clean() {
        var a = openSignOut(desk(), 0)
        verify(dlgFind(a, "signOutBody").text.indexOf("already on the server") >= 0)
        compare(dlgFind(a, "signOutSyncFirst").visible, false)
        dlgFind(a, "signOutNow").clicked()
        compare(a.session.loggedIn, false)
    }
    function test_signout_dialog_pending_syncs_then_signs_out() {
        var a = openSignOut(desk(), 4)
        verify(dlgFind(a, "signOutBody").text.indexOf("4 change") >= 0 && dlgFind(a, "signOutBody").text.indexOf("lost") < 0)
        var first = dlgFind(a, "signOutSyncFirst")
        compare(first.visible, true)
        compare(first.text, "Sync now, then sign out")
        compare(dlgFind(a, "signOutNow").text, "Sign out without syncing")
        first.clicked()
        compare(a.sync.calls, 1)
        compare(a.session.loggedIn, true)
        a.sync.finish(true)
        compare(a.session.loggedIn, false)
    }
    function test_signout_dialog_pending_failure_keeps_session() {
        var a = openSignOut(desk(), 2)
        dlgFind(a, "signOutSyncFirst").clicked()
        a.sync.finish(false, "Server unreachable")
        compare(a.session.loggedIn, true)
        compare(dlgFind(a, "signOutStatus").visible, true)
        verify(dlgFind(a, "signOutStatus").text.indexOf("Could not sync everything") >= 0)
    }

    // R3U-7: Cancel while "Sync now, then sign out" runs must really cancel
    function test_signout_cancel_during_sync_does_not_sign_out() {
        var a = openSignOut(desk(), 3)
        dlgFind(a, "signOutSyncFirst").clicked()
        compare(a.sync.state, "syncing")
        var cancel = walk(a.Overlay.overlay, function (it) { return it.text === "Cancel" && it.visible && it.DialogButtonBox !== undefined && it.DialogButtonBox.buttonRole === DialogButtonBox.RejectRole })
        verify(cancel, "Cancel button")
        compare(cancel.enabled, true)
        cancel.clicked()
        tryVerify(function () { return dlgFind(a, "signOutBody") === null || !dlgFind(a, "signOutBody").visible })
        a.sync.finish(true)
        wait(50)
        compare(a.session.loggedIn, true, "the sync finished after Cancel: still signed in")
    }
    // R3U-7: when syncNow() cannot start the buttons come back and the failure is shown
    function test_signout_sync_that_cannot_start_does_not_lock_the_dialog() {
        var a = openSignOut(desk(), 3)
        a.sync.refuseToStart = true
        dlgFind(a, "signOutSyncFirst").clicked()
        compare(dlgFind(a, "signOutSyncFirst").enabled, true)
        compare(dlgFind(a, "signOutNow").enabled, true)
        compare(dlgFind(a, "signOutStatus").visible, true)
        compare(a.session.loggedIn, true)
    }

    function test_shortcut_is_listed() {
        var a = desk(); settings(a)
        verify(walk(a.contentItem, function (it) { return it.Accessible && it.Accessible.name && it.Accessible.name.indexOf("Sync now") === 0 && it.Accessible.name.indexOf("Ctrl+R") > 0 }) !== null)
    }
}
