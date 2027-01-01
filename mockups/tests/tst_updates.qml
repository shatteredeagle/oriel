import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"

// Settings, Updates (docs/updates.md), desktop and phone, against MockUpdates: the "Check for updates on start" switch and its
// preference (on by default), "Check now" and its inline result (latest, newer, offline, rate limited), the Update button only
// when a newer version waits ("Open release page" when this platform cannot self-install), no install part on iOS, the whole
// section hidden for a Play copy, progress and failure states, the accessible names, and the notice on start.
TestCase {
    id: tc
    name: "Updates"
    when: windowShown
    visible: true
    width: 700; height: 300

    Component { id: deskC; MockMain {} }
    Component { id: appC; MockMobileMain {} }

    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.objectName === name }) }
    function visibleByName(root, name) { return walk(root, function (it) { return it.objectName === name && it.visible }) }

    function desk() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1000; a.height = 900
        tryVerify(function () { return a.player.hasBook })
        a.navigate("settings")
        tryVerify(function () { return byName(a.contentItem, "checkUpdatesSwitch") !== null })
        return a
    }
    function phone() {
        var a = createTemporaryObject(appC, null)
        verify(a)
        a.width = 360; a.height = 900
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        a.selectTab(3)
        var st = a.currentStack.currentItem
        tryVerify(function () { return byName(st, "checkUpdatesSwitch") !== null })
        return a
    }
    function accName(it) { return it.Accessible.name }

    // ---------------------------------------------------------------- desktop
    function test_desktop_switch_is_on_by_default_and_persists_in_prefs() {
        var a = desk()
        var cb = byName(a.contentItem, "checkUpdatesSwitch")
        verify(cb.visible)
        compare(cb.checked, true)
        verify(accName(cb).length > 0)
        compare(a.prefs.checkUpdates, true)
        cb.toggle(); cb.toggled()
        compare(a.prefs.checkUpdates, false)
        cb.toggle(); cb.toggled()
        compare(a.prefs.checkUpdates, true)
    }
    function test_desktop_check_now_shows_the_result_inline() {
        var a = desk()
        var u = a.updater
        var btn = byName(a.contentItem, "checkNowButton")
        verify(btn.visible && btn.enabled)
        verify(accName(btn).length > 0 && btn.Accessible.description.length > 0)
        compare(visibleByName(a.contentItem, "updateButton"), null, "no Update button before a check")
        btn.clicked()
        compare(u.checkCalls, 1)
        var st = byName(a.contentItem, "updateStatus")
        compare(st.text, "You are on the latest version 0.2.1")
        compare(visibleByName(a.contentItem, "updateButton"), null, "no Update button when up to date")

        u.nextResult = "offline"; btn.clicked()
        verify(st.text.indexOf("Could not reach GitHub") === 0)
        u.nextResult = "limited"; btn.clicked()
        verify(st.text.indexOf("limiting requests") >= 0)
        compare(visibleByName(a.contentItem, "updateButton"), null)
    }
    function test_desktop_update_button_only_when_newer() {
        var a = desk()
        var u = a.updater
        u.nextResult = "newer"
        byName(a.contentItem, "checkNowButton").clicked()
        var st = byName(a.contentItem, "updateStatus")
        compare(st.text, "Version 0.3.0 is available")
        var up = visibleByName(a.contentItem, "updateButton")
        verify(up, "Update button shows")
        compare(up.text, "Update")
        verify(accName(up).length > 0 && up.Accessible.description.length > 0)
        var notes = visibleByName(a.contentItem, "updateNotes")
        verify(notes && notes.text.indexOf("faster sync") >= 0)
        up.clicked()
        compare(u.updateCalls, 1)
        compare(u.state, "downloading")
        var pb = visibleByName(a.contentItem, "updateProgress")
        verify(pb, "progress shows while downloading")
        verify(accName(pb).length > 0)
        compare(up.enabled, false, "no second press while busy")
        verify(visibleByName(a.contentItem, "updateCancelButton"))
        u.finishFailure("The download failed. Nothing was installed.")
        compare(st.text, "The download failed. Nothing was installed.")
        verify(visibleByName(a.contentItem, "updateButton"), "can try again after a failure")
        compare(visibleByName(a.contentItem, "updateProgress"), null)
    }
    function test_desktop_open_release_page_wording_and_restart() {
        var a = desk()
        var u = a.updater
        u.installable = false
        u.nextResult = "newer"
        byName(a.contentItem, "checkNowButton").clicked()
        var up = visibleByName(a.contentItem, "updateButton")
        compare(up.text, "Open release page")
        compare(accName(up), "Open release page")
        u.installable = true
        u.restartPending = true
        var rs = visibleByName(a.contentItem, "updateRestartButton")
        verify(rs, "Restart now shows after an AppImage update")
        verify(accName(rs).length > 0)
        byName(a.contentItem, "checkNowButton").clicked()    // a new check must not hide Restart now
        verify(visibleByName(a.contentItem, "updateRestartButton"))
        rs.clicked()
        compare(u.restartCalls, 1)
    }
    function test_desktop_section_hidden_for_a_play_copy() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1000; a.height = 900
        a.updater.supported = false
        a.navigate("settings")
        wait(100)
        compare(visibleByName(a.contentItem, "checkUpdatesSwitch"), null)
        compare(visibleByName(a.contentItem, "checkNowButton"), null)
    }
    function test_desktop_ios_has_no_install_part() {
        var a = desk()
        a.updater.installVisible = false
        a.updater.nextResult = "newer"
        byName(a.contentItem, "checkNowButton").clicked()
        compare(byName(a.contentItem, "updateStatus").text, "Version 0.3.0 is available")
        compare(visibleByName(a.contentItem, "updateButton"), null)
    }
    function test_desktop_checks_once_on_start_and_announces() {
        var a = createTemporaryObject(deskC, null)
        verify(a)
        a.width = 1000; a.height = 900
        a.updater.nextResult = "newer"
        tryCompare(a.updater, "startupCalls", 1, 8000)
        compare(a.updater.state, "available")
        tryVerify(function () { return a.undoNotice.visible }, 2000)
        verify(a.undoNotice.text.indexOf("0.3.0") >= 0)
        compare(a.undoNotice.action, "Settings")
    }

    function test_desktop_release_candidates_switch_is_off_and_toggles() {
        var a = desk()
        var cb = byName(a.contentItem, "includePrereleasesSwitch")
        verify(cb.visible)
        compare(cb.checked, false)
        verify(accName(cb).length > 0 && cb.Accessible.description.length > 0)
        cb.toggle(); cb.toggled()
        compare(a.updater.includePrereleases, true)
        cb.toggle(); cb.toggled()
        compare(a.updater.includePrereleases, false)
    }
    function test_phone_release_candidates_switch_is_off_and_toggles() {
        var a = phone()
        var st = a.currentStack.currentItem
        var sw = byName(st, "includePrereleasesSwitch")
        verify(sw.visible)
        verify(sw.Accessible.name.indexOf("Include release candidates") === 0)
        compare(sw.on, false)
        sw.flipped(true)
        compare(a.updater.includePrereleases, true)
        sw.flipped(false)
        compare(a.updater.includePrereleases, false)
    }

    // ---------------------------------------------------------------- phone
    function test_phone_switch_check_now_and_update() {
        var a = phone()
        var st = a.currentStack.currentItem
        var sw = byName(st, "checkUpdatesSwitch")
        verify(sw.visible)
        verify(sw.Accessible.name.length > 0)
        compare(sw.on, true)
        sw.flipped(false)
        compare(a.prefs.checkUpdates, false)
        tryCompare(sw, "on", false)
        sw.flipped(true)
        compare(a.prefs.checkUpdates, true)

        var row = byName(st, "checkNowRow")
        verify(row.visible && row.enabled)
        verify(row.Accessible.name.indexOf("Check now") === 0)
        compare(visibleByName(st, "updateRow"), null)
        row.clicked()
        compare(a.updater.checkCalls, 1)
        verify(row.Accessible.name.indexOf("You are on the latest version 0.2.1") > 0)
        a.updater.nextResult = "offline"
        row.clicked()
        verify(row.Accessible.name.indexOf("Could not reach GitHub") > 0)

        a.updater.nextResult = "newer"
        row.clicked()
        var up = visibleByName(st, "updateRow")
        verify(up, "Update row shows for a newer version")
        compare(up.label, "Update")
        verify(up.note.indexOf("installer") < 0, "the note must not promise a system installer: AppImage and macOS do not use one")
        up.clicked()
        compare(a.updater.updateCalls, 1)
        verify(visibleByName(st, "updateProgress"))
        compare(up.enabled, false)
        a.updater.finishInstall()
        verify(row.Accessible.name.indexOf("installer is open") > 0)
    }
    function test_phone_ios_and_play() {
        var a = phone()
        var st = a.currentStack.currentItem
        a.updater.installVisible = false
        a.updater.nextResult = "newer"
        byName(st, "checkNowRow").clicked()
        compare(visibleByName(st, "updateRow"), null)
        a.updater.supported = false
        tryCompare(byName(st, "checkUpdatesSwitch"), "visible", false)
        compare(visibleByName(st, "checkNowRow"), null)
    }
    function test_phone_start_notice() {
        var a = createTemporaryObject(appC, null)
        verify(a)
        a.width = 360; a.height = 900
        a.updater.nextResult = "newer"
        tryCompare(a.updater, "startupCalls", 1, 8000)
        tryVerify(function () { return a.snackbar.text.indexOf("0.3.0") >= 0 }, 2000)
    }
}
