import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/components"
import "../../qml/components/SignOutText.js" as SignOutText

// Round 3 UX fixes on the desktop shell, against the mocks: licences text, the disconnect question, the Confirm revoke step that
// survives a refresh, the sign-in cue, debounced search, Authors/Series while loading, the Remove Download question, Undo for
// bookmarks and highlights, and the plural wording (R3U-6, 11, 12, 15, 22, 23, 24, 25 and the leftover of U1).
TestCase {
    id: tc
    name: "R3U"
    when: windowShown

    Component { id: appC; MockMain {} }
    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "app")
        a.width = 1100; a.height = 760
        a.requestActivate()
        return a
    }
    function walk(item, fn) {
        if (fn(item)) return item
        var kids = item.children || []
        for (var i = 0; i < kids.length; ++i) { var r = walk(kids[i], fn); if (r) return r }
        return null
    }
    function findData(item, name) {       // popups are not visual children: look through data
        if (item.objectName === name) return item
        var d = item.data || []
        for (var i = 0; i < d.length; ++i) { var r = findData(d[i], name); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.objectName === name }) }
    function settings(a) {
        a.navigate("settings")
        tryVerify(function () { return byName(a.contentItem, "signOutButton") !== null && byName(a.contentItem, "signOutButton").visible })
    }

    // R3U-6: the Licences text comes from appInfo (C++ reads the resource), not from an XMLHttpRequest on qrc:
    function test_notices_come_from_appinfo() {
        var a = app(); settings(a)
        var sv = walk(a.contentItem, function (x) { return x.noticesText !== undefined && x.info !== undefined })
        verify(sv)
        sv.info = createTemporaryObject(Qt.createComponent("../../qml/mock/MockAppInfo.qml"), sv)
        sv.loadNotices()
        verify(sv.noticesText.indexOf("Third-party notices") >= 0, sv.noticesText)
        sv.noticesText = ""; sv.info = null
        sv.loadNotices()
        verify(sv.noticesText.indexOf("not bundled") >= 0, "no appInfo: the fallback sentence")
    }

    // R3U-12: Disconnect asks first and says what it costs
    function test_disconnect_asks_first() {
        var a = app(), s = a.session
        settings(a)
        s.gwSet({ phase: "approved", paired: true, url: "https://oriel.example.com", fingerprint: "AAAA-BBBB" })
        var b = walk(a.contentItem, function (x) { return x.objectName === "disconnectButton" && x.visible })
        verify(b); compare(b.text, "Disconnect this device")
        b.clicked()
        compare(s.gw.paired, true, "first tap only asks")
        compare(b.text, "Confirm disconnect")
        var shown = walk(a.contentItem, function (x) { return x.objectName === "disconnectWarning" && x.visible })
        verify(shown, "the warning is shown")
        walk(a.contentItem, function (x) { if (x.objectName === "disconnectCancel" && x.visible) { x.clicked(); return true } return false })
        compare(b.text, "Disconnect this device")
        compare(s.gw.paired, true)
        b.clicked(); b.clicked()
        compare(s.gw.paired, false)
    }

    // R3U-24: the second tap of Revoke is still waiting after the list was rebuilt by a refresh
    function test_confirm_revoke_survives_refresh() {
        var a = app(), s = a.session
        settings(a)
        s.gwSet({ phase: "approved", paired: true, canApprove: true, url: "https://oriel.example.com", deviceId: "dev_mock1" })
        s.gatewayRefreshDevices()
        var panel = walk(a.contentItem, function (x) { return x.confirmingId !== undefined })
        verify(panel)
        var revokes = []
        walk(panel, function (x) { if (x.text === "Revoke" && x.enabled) revokes.push(x); return false })
        verify(revokes.length >= 1)
        revokes[0].clicked()
        compare(panel.confirmingId, "dev_old1")
        s.gatewayRefreshDevices()
        s.gwSet({ devicesMessage: "refreshed" })     // the JSON is parsed again: every row is created again
        wait(50)
        var confirms = []
        walk(panel, function (x) { if (x.text === "Confirm revoke") confirms.push(x); return false })
        verify(confirms.length >= 1, "Confirm revoke is still there after a refresh")
    }

    // R3U-25: "Signing you in" only while the automatic sign-in runs
    function test_cue_says_signing_in_only_while_it_is_true() {
        var a = app(), s = a.session
        s.loggedIn = false
        var l = a.loginPage
        l.passText = ""
        var cue = walk(l, function (x) { return x.fieldsFilled !== undefined && x.autoSignIn !== undefined })
        verify(cue)
        s.gatewayRequestAccess("https://oriel.example.com"); s.gatewayDecide("approved")
        compare(cue.visible, true)
        verify(cue.message.indexOf("Press Sign In") >= 0)
        l.serverText = "abs.example.com"; l.userText = "reader"; l.passText = "x"     // typing now starts nothing
        compare(cue.fieldsFilled, true)
        verify(cue.message.indexOf("Signing you in") < 0, cue.message)
        compare(a.session.busy, false)
    }

    // R3U-11: typing does not re-walk the library on every key; the lists follow after a pause, and clearing is immediate
    function test_search_is_debounced() {
        var a = app()
        a.searchDelay = 120
        a.searchText = "verne"
        compare(a.appliedQuery, "", "not applied yet")
        tryCompare(a, "appliedQuery", "verne", 1500)
        a.searchText = "verne x"
        a.searchText = "verne xy"
        compare(a.appliedQuery, "verne")
        tryCompare(a, "appliedQuery", "verne xy", 1500)
        a.searchText = ""
        compare(a.appliedQuery, "", "clearing applies at once")
    }

    // R3U-11: only the visible mode filters the library
    function test_inactive_view_does_not_filter() {
        var a = app()
        a.searchDelay = 0
        a.viewMode = "grid"
        var lv = walk(a.contentItem, function (x) { return x.shownCount !== undefined && x.seriesPage !== undefined })
        verify(lv)
        a.searchText = "verne"
        var gridCount = lv.shownCount
        verify(gridCount > 0 && gridCount < 67)
        a.viewMode = "list"
        compare(lv.shownCount, gridCount, "the list caught up when it became the active mode")
    }

    // R3U-15: a role change without a reset (what the real model does) reaches the series banner and the Authors counts
    function test_data_changed_reaches_series_banner() {
        var a = app(), lib = a.library
        var series = ""
        for (var i = 0; i < lib.count && !series.length; ++i) if (lib.get(i).series.length) series = lib.get(i).series.replace(/\s*#[\d.]+$/, "")
        verify(series.length)
        a.showFiltered("series", series)
        var hdr = walk(a.contentItem, function (x) { return x.objectName === "seriesHeader" && x.visible })
        tryVerify(function () { hdr = walk(a.contentItem, function (x) { return x.objectName === "seriesHeader" }); return !!hdr })
        var finishedBefore = hdr.summary.finishedCount !== undefined ? hdr.summary.finishedCount : hdr.summary.finished
        var ids = []
        for (var j = 0; j < lib.count; ++j) if (lib.get(j).series.replace(/\s*#[\d.]+$/, "") === series) ids.push(lib.get(j).bookId)
        var target = ids[0]
        var o = Object.assign({}, lib.finishedById); o[target] = true
        var resets = 0
        lib.modelReset.connect(function () { ++resets })
        var before = lib.patchCount
        lib.finishedById = o
        compare(lib.patchCount, before + 1, "changed in place")
        compare(resets, 0, "no model reset")
        tryVerify(function () { var f = hdr.summary.finishedCount !== undefined ? hdr.summary.finishedCount : hdr.summary.finished; return f > finishedBefore }, 2000, "banner counts the finished book")
    }

    // U1: Authors and Series do not claim "No authors yet" while the library loads
    function test_group_views_say_loading() {
        var a = app()
        var lib = a.library
        lib.libraryId = "no-such-library"      // not empty; use the real flag below instead
        lib.libraryId = ""
        var gv = walk(a.contentItem, function (x) { return x.kind === "author" && x.rows !== undefined && x.shownCount !== undefined })
        verify(gv)
        var empty = walk(gv, function (x) { return x.heading !== undefined && x.body !== undefined })
        verify(empty)
        lib.clear()
        lib.loading = true
        compare(empty.heading, "Loading your library")
        lib.loading = false
        gv.rebuild()
        compare(empty.heading, "No authors yet")
    }

    // R3U-22: Remove Download asks; Cancel keeps the files
    function test_remove_download_asks_from_now_playing() {
        var a = app()
        var id = String(a.player.bookId)
        a.downloads.seed([id])
        a.navigate("nowplaying")
        var npv = walk(a.contentItem, function (x) { return x.dlState !== undefined && x.canMark !== undefined })
        verify(npv, "Now Playing view")
        var dlg = findData(npv, "removeDownloadDialog")
        verify(dlg)
        var btn = walk(a.contentItem, function (x) { return x.text === "Remove Download" && x.visible })
        tryVerify(function () { btn = walk(a.contentItem, function (x) { return x.text === "Remove Download" && x.visible }); return !!btn })
        btn.clicked()
        tryVerify(function () { return dlg.opened })
        compare(a.downloads.stateOf(id), "done", "nothing removed yet")
        dlg.reject()
        tryVerify(function () { return !dlg.opened })
        compare(a.downloads.stateOf(id), "done")
        btn.clicked()
        tryVerify(function () { return dlg.opened })
        dlg.accept()
        compare(a.downloads.stateOf(id), "")
    }

    // R3U-22: deleting a bookmark offers Undo, and Undo puts it back
    function test_bookmark_delete_has_undo() {
        var a = app(), p = a.player
        a.navigate("nowplaying")
        var bl = walk(a.contentItem, function (x) { return x.removeAt !== undefined && x.hasBookmarks !== undefined })
        verify(bl)
        var n = p.bookmarks.count
        verify(n >= 2)
        var t = p.bookmarks.get(0).timeSec, title = p.bookmarks.get(0).title
        bl.removeAt(0)
        compare(p.bookmarks.count, n - 1)
        compare(a.undoNotice.visible, true)
        compare(a.undoNotice.text, "Bookmark deleted")
        var u = byName(a.undoNotice, "undoButton")
        verify(u); u.clicked()
        compare(p.bookmarks.count, n)
        var found = false
        for (var i = 0; i < p.bookmarks.count; ++i) if (p.bookmarks.get(i).timeSec === t && p.bookmarks.get(i).title === title) found = true
        verify(found, "the bookmark is back")
    }

    // R3U-23: plural wording without "(s)", for one and for many
    function test_plurals() {
        compare(SignOutText.body(1).indexOf("1 change from this device has not reached"), 0)
        compare(SignOutText.body(3).indexOf("3 changes from this device have not reached"), 0)
        compare(SignOutText.heldText({ label: "al@x.org", count: 1 }), "1 change is waiting for al@x.org.")
        compare(SignOutText.heldText({ label: "", count: 2 }), "2 changes are waiting for another account.")
        verify(SignOutText.body(5).indexOf("(s)") < 0)
    }
}
