import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// Phone shell tests (A4 M1): navigation, back order, MiniPlayer, sheet host, size classes, Home, Downloads, Settings, Login.
TestCase {
    id: tc
    name: "MobileShell"
    when: windowShown

    Component { id: appC; MockMobileMain {} }
    Component { id: sheetC; ChoiceSheet { title: "Pick"; options: [{ text: "A", value: 1 }, { text: "B", value: 2 }]; current: 1 } }

    function app() {
        var a = createTemporaryObject(appC, null)
        verify(a, "mobile app created")
        a.width = 360; a.height = 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)     // a layout pass, so item positions are real
        return a
    }
    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function find(item, pred) { var r = null; walk(item, function (x) { if (!r && pred(x)) r = x }); return r }

    function test_sets_mobile_theme() {
        var a = app()
        compare(Theme.isMobile, true)
        compare(Theme.touchMin, 48); compare(Theme.gutter, 16); compare(Theme.sheetRadius, 16)
        a.colorScheme = "dark"
        compare(Theme.isDark, true)
        verify(Theme.window.hslLightness < 0.5)
        a.colorScheme = "light"
        compare(Theme.isDark, false)
        verify(Theme.window.hslLightness > 0.5)
    }

    function test_size_class_breakpoints() {
        var a = app()
        var table = [[599, "compact"], [600, "medium"], [839, "medium"], [840, "expanded"], [360, "compact"], [1280, "expanded"]]
        for (var i = 0; i < table.length; ++i) {
            a.width = table[i][0]
            tryCompare(Theme, "windowWidth", table[i][0])
            compare(Theme.sizeClass, table[i][1], "width " + table[i][0])
            compare(a.railMode, table[i][1] !== "compact")
        }
        a.width = 360
        tryCompare(a.navRail, "visible", false)
        tryCompare(a.tabBar, "visible", true)
        a.width = 700
        tryCompare(a.navRail, "visible", true)
        tryCompare(a.tabBar, "visible", false)
    }

    function test_tab_switching() {
        var a = app()
        compare(a.currentTab, "home")
        a.selectTab(1); compare(a.currentTab, "library")
        a.selectTab(2); compare(a.currentTab, "downloads")
        a.selectTab(3); compare(a.currentTab, "settings")
        a.selectTab(0); compare(a.currentTab, "home")
        // every tab has its own stack with its root page
        compare(a.currentStack.depth, 1)
        verify(a.currentStack.currentItem !== null)
    }

    function test_tab_buttons_click() {
        var a = app()
        var btn = find(a.tabBar, function (x) { return x.railStyle !== undefined && x.glyph === "download" })
        verify(btn, "downloads tab button")
        mouseClick(btn)
        compare(a.currentTab, "downloads")
        compare(btn.current, true)
    }

    function test_tab_has_download_badge() {
        var a = app()
        compare(a.downloadsBadge, String(a.downloads.activeCount))
        verify(a.downloads.activeCount > 0)
    }

    function test_open_book_pushes_and_retap_pops() {
        var a = app()
        a.selectTab(1)
        a.openBook(a.library.get(0).bookId)
        tryCompare(a.currentStack, "depth", 2)
        a.selectTab(1)                      // the active tab again: back to its root
        tryCompare(a.currentStack, "depth", 1)
        a.selectTab(0)
        compare(a.stackDepth, 1)            // other tabs untouched
    }

    function test_open_group_pushes_filtered_library() {
        var a = app()
        a.openGroup("series", "Oz")
        tryCompare(a.currentStack, "depth", 2)
        compare(a.currentStack.currentItem.filterKind, "series")
        compare(a.currentStack.currentItem.filterValue, "Oz")
    }

    function test_back_order_sheet_then_stack_then_leave() {
        var a = app()
        compare(a.handleBack(), false, "tab root: the system leaves the app")
        a.openBook(a.library.get(0).bookId)
        tryCompare(a.currentStack, "depth", 2)
        var s = a.openSheet(sheetC, {})
        verify(s, "sheet created")
        tryCompare(s, "isOpen", true)
        compare(a.handleBack(), true, "first back closes the sheet")
        compare(a.currentStack.depth, 2, "the page is still there")
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
        compare(a.handleBack(), true, "second back pops the page")
        tryCompare(a.currentStack, "depth", 1)
        compare(a.handleBack(), false, "third back leaves")
    }

    function test_back_closes_now_playing_first() {
        var a = app()
        a.openNowPlaying()
        verify(a.nowPlayingSheet !== null)
        tryCompare(a, "nowPlayingOpen", true)
        compare(a.handleBack(), true)
        tryCompare(a, "nowPlayingOpen", false)
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
        a.openNowPlaying(); a.openNowPlaying()     // a second call does not stack another sheet
        compare(a.sheetHost.entries.length, 1)
    }

    function test_mini_player_visibility() {
        var a = app()
        var mini = find(a.contentItem, function (x) { return x.skipForward !== undefined && x.openRequested !== undefined })
        verify(mini, "mini player")
        compare(mini.visible, true)
        compare(mini.height, 64)
        a.player.hasBook = false
        compare(mini.visible, false)
        a.player.hasBook = true
        compare(mini.visible, true)
    }

    function test_mini_player_opens_now_playing_and_buttons_work() {
        var a = app()
        var mini = find(a.contentItem, function (x) { return x.skipForward !== undefined && x.openRequested !== undefined })
        var pos = a.player.positionSec
        var fwd = find(mini, function (x) { return x.glyph === "fwd" })
        verify(fwd); compare(fwd.width, 48); compare(fwd.height, 48)
        mouseClick(fwd)
        compare(a.player.positionSec, pos + a.prefs.skipForward)
        var play = find(mini, function (x) { return x.glyph === "play" })
        verify(play)
        mouseClick(play)
        compare(a.player.playing, true)
        a.player.pause()
        mouseClick(mini, 100, 32)           // the text area opens Now Playing
        tryCompare(a, "nowPlayingOpen", true)
    }

    function test_sheet_host_scrim_closes_and_destroys() {
        var a = app()
        var s = a.openSheet(sheetC, {})
        tryCompare(s, "isOpen", true)
        wait(300)
        mouseClick(a.contentItem, 180, 40)  // the scrim above the sheet
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
        compare(a.handleBack(), false)
    }

    function test_choice_sheet_picks_and_closes() {
        var a = app()
        var s = a.openSheet(sheetC, {})
        var got = []
        s.picked.connect(function (v) { got.push(v) })
        wait(300)
        var row = find(s, function (x) { return x.Accessible && x.Accessible.name === "B" })
        verify(row, "row B")
        mouseClick(row)
        compare(got, [2])
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
    }

    function test_snackbar_action() {
        var a = app()
        var hit = 0
        a.showSnackbar("Removed X", "Undo", function () { hit++ })
        tryCompare(a.snackbar, "shown", true)
        compare(a.snackbar.text, "Removed X")
        var btn = find(a.snackbar, function (x) { return x.Accessible && x.Accessible.name === "Undo" })
        verify(btn); verify(btn.height >= 48)
        mouseClick(btn)
        compare(hit, 1)
        tryCompare(a.snackbar, "shown", false)
        a.showSnackbar("Plain", "", null)
        tryCompare(a.snackbar, "visible", true)
        a.snackbar.dismiss()
        tryCompare(a.snackbar, "visible", false)
    }

    function test_play_book_starts_playback_without_opening() {
        var a = app()
        var id = a.library.get(3).bookId
        a.playBook(id)
        compare(a.player.bookId, id)
        compare(a.player.playing, true)
        compare(a.currentStack.depth, 1)
        compare(a.sheetHost.entries.length, 0)
        a.player.pause()
    }

    function test_font_scale_applies() {
        var a = app()
        var base = Theme.basePt
        a.fontScale = 2.0
        tryCompare(Theme, "fontScale", 2.0)
        fuzzyCompare(Theme.basePt, base * 2, 0.01)
        a.fontScale = 1.0
        tryCompare(Theme, "fontScale", 1.0)
    }

    function test_platform_font_scale_reaches_theme() {
        var a = app()
        compare(Theme.fontScale, 1.0)
        a.platform.fontScale = 1.4
        tryCompare(Theme, "fontScale", 1.4)
        a.platform.fontScale = 1.0
        tryCompare(Theme, "fontScale", 1.0)
    }

    function test_safe_area_override_reaches_theme() {
        var a = app()
        a.insetsOverride = { top: 30, bottom: 20, left: 5, right: 6 }
        tryCompare(Theme, "safeTop", 30)
        compare(Theme.safeBottom, 20); compare(Theme.safeLeft, 5); compare(Theme.safeRight, 6)
        compare(a.tabBar.implicitHeight, Theme.tabBarHeight + 20)
    }

    // ------------------------------------------------------------------ Home
    function homePage(a) { a.selectTab(0); return a.currentStack.currentItem }

    function test_home_shelves() {
        var a = app()
        var h = homePage(a)
        tryVerify(function () { return h.continueRows.length > 0 })
        verify(h.continueRows.length <= 10)
        for (var i = 0; i < h.continueRows.length; ++i)
            verify((h.continueRows[i].progress > 0 || h.continueRows[i].ebookProgress > 0) && !h.continueRows[i].isFinished)
        a.player.pause()
        var other = h.continueRows[h.continueRows.length - 1].bookId
        a.playBook(other)
        tryVerify(function () { return h.continueRows[0].bookId === other }, 2000, "the loaded book is first")
        a.player.pause()
        verify(h.recentRows.length > 0 && h.recentRows.length <= 10)
        for (var j = 1; j < h.recentRows.length; ++j) verify(h.recentRows[j - 1].addedAt >= h.recentRows[j].addedAt)
        tryVerify(function () { return h.downloadedCount > 0 })
        compare(h.cardStatus({ progress: 0.4, isFinished: false, durationSec: 3600, ebookProgress: 0.12, hasEbook: true }), "Listened 40% · Read 12%")
    }

    function test_home_orders_continue_by_last_update() {
        var a = app()
        var h = homePage(a)
        tryVerify(function () { return h.continueRows.length > 2 })
        var loaded = String(a.player.bookId)
        var ids = h.continueRows.map(function (r) { return r.bookId }).filter(function (id) { return id !== loaded })
        var older = ids[0], newer = ids[1]
        var m = {}
        m[older] = 1700000000000; m[newer] = 1700000900000       // newer was listened to later
        a.library.lastUpdateById = m
        tryVerify(function () {
            var now = h.continueRows.map(function (r) { return r.bookId }).filter(function (id) { return id !== loaded })
            return now.indexOf(newer) >= 0 && now.indexOf(newer) < now.indexOf(older)
        }, 2000, "most recently listened comes first")
    }

    function test_home_cover_tap_opens_now_playing_paused_text_tap_opens_book() {
        var a = app()
        var h = homePage(a)
        tryVerify(function () { return h.continueRows.length > 1 })
        var second = h.continueRows[1].bookId
        var t = h.continueRows[1].title.replace(/\s*\(.*$/, "")
        var cover = find(h, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Open " + t + ",") === 0 })
        verify(cover, "cover button of the second Continue entry")
        verify(cover.width >= 48 && cover.height >= 48)
        a.player.pause()
        cover.clicked()
        compare(a.player.bookId, second)
        compare(a.player.playing, false, "a tap never starts audio")
        verify(a.nowPlayingSheet, "full-screen player opened")
        compare(a.currentStack.depth, 1, "no page pushed")
        // already loaded and playing: a tap keeps the state, does not toggle
        a.closeSheet()
        a.player.play()
        cover.clicked()
        compare(a.player.playing, true)
        a.player.pause()
        a.resetNavigation()
        var text = find(h, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name === "Open " + t })
        verify(text, "text button")
        text.clicked()
        tryCompare(a.currentStack, "depth", 2)
    }

    function test_home_refresh() {
        var a = app()
        var h = homePage(a)
        h.refresh()
        compare(h.refreshing, true)
        compare(a.sync.calls, 1, "Home asks the core to sync (not the old library refresh)")
        h.refresh()
        compare(a.sync.calls, 1, "ignored while a pass runs")
        a.sync.finish(true)
        tryCompare(h, "refreshing", false)
        h.scrollToTop()
    }

    // ------------------------------------------------------------------ Sync now (docs/sync.md)
    function test_home_button_and_pull_start_a_sync() {
        var a = app()
        var h = homePage(a)
        var btn = find(h, function (x) { return x.Accessible && x.Accessible.name === "Sync now" })
        verify(btn, "an accessible Sync now button on Home")
        mouseClick(btn)
        compare(a.sync.calls, 1)
        compare(a.syncing, true)
        compare(btn.enabled, false, "no second pass while one runs")
        var busy = find(h, function (x) { return x.Accessible && x.Accessible.name === "Syncing" })
        verify(busy, "the button says Syncing while it runs")
        a.sync.finish(true)
        tryCompare(a, "syncing", false)
        tryCompare(a.snackbar, "shown", true)
        compare(a.snackbar.text, "Synced just now")
        // pulling down past the threshold and letting go does the same
        h.flick.contentY = -120
        h.flick.dragEnded()
        compare(a.sync.calls, 2)
        a.sync.finish(true)
        // a short pull does nothing
        h.flick.contentY = -30
        h.flick.dragEnded()
        compare(a.sync.calls, 2)
    }

    function test_sync_error_shows_a_notice_with_retry() {
        var a = app()
        var h = homePage(a)
        h.refresh()
        a.sync.finish(false, "Server unreachable")
        tryCompare(a.snackbar, "shown", true)
        compare(a.snackbar.text, "Sync failed: Server unreachable")
        compare(a.snackbar.actionText, "Retry")
        var retry = find(a.snackbar, function (x) { return x.Accessible && x.Accessible.name === "Retry" })
        verify(retry, "Retry has an accessible name")
        mouseClick(retry)
        compare(a.sync.calls, 2)
        compare(a.sync.state, "syncing")
        a.sync.finish(true)
    }

    function test_library_pull_to_refresh() {
        var a = app()
        a.selectTab(1)
        var lib = a.currentStack.currentItem
        verify(lib.canPull, "the tab root can pull")
        var grid = find(lib, function (x) { return x.Accessible && x.Accessible.name === "Book covers" })
        verify(grid, "grid")
        grid.contentY = -120
        grid.dragEnded()
        compare(a.sync.calls, 1)
        a.sync.finish(true)
        grid.contentY = -20
        grid.dragEnded()
        compare(a.sync.calls, 1, "short pull ignored")
        // inside a series or author the pull is off: it is the whole library that syncs
        a.openGroup("series", "The Chronicles")
        tryCompare(a.currentStack, "depth", 2)
        verify(!a.currentStack.currentItem.canPull)
        a.handleBack()
    }

    function test_settings_sync_row() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var row = find(st, function (x) { return x.objectName === "syncNowRow" })
        verify(row && row.visible, "Sync now row in Settings")
        compare(row.value, "Not synced since the app started.")
        a.sync.lastSyncedMs = Date.now() - 5 * 60000      // the core pulled on start: the real time shows, not "not synced"
        verify(row.value.indexOf("Last synced at") === 0, row.value)
        a.sync.lastSyncedMs = 0
        verify(row.Accessible.name.indexOf("Sync now") === 0)
        row.clicked()
        compare(a.sync.calls, 1)
        tryCompare(row, "value", "Syncing…")
        compare(row.enabled, false)
        a.sync.finish(false, "Server unreachable")
        tryCompare(row, "value", "Sync failed: Server unreachable")
        compare(row.label, "Retry sync")
        compare(a.snackbar.shown, false, "Settings shows the result itself")
        row.clicked()
        compare(a.sync.calls, 2)
        a.sync.finish(true)
        tryVerify(function () { return row.value.indexOf("Synced just now") === 0 })
        compare(row.label, "Sync now")
    }

    function test_without_a_sync_object_home_falls_back_to_the_library_refresh() {
        var a = app()
        a.sync = null
        var h = homePage(a)
        h.refresh()
        compare(h.refreshing, true)
        tryCompare(h, "refreshing", false)
    }

    // ------------------------------------------------------------------ Downloads
    function test_downloads_remove_with_undo() {
        var a = app()
        a.selectTab(2)
        var d = a.currentStack.currentItem
        var n = a.downloads.count
        tryCompare(d, "count", n)
        var id = a.downloads.model.get(0).bookId
        d.removeWithUndo(id, "Dracula")
        compare(d.count, n - 1, "hidden at once")
        compare(a.downloads.count, n, "not deleted yet")
        tryCompare(a.snackbar, "shown", true)
        var undo = find(a.snackbar, function (x) { return x.Accessible && x.Accessible.name === "Undo" })
        mouseClick(undo)
        compare(d.count, n)
        compare(a.downloads.count, n)
        // without Undo it is deleted
        d.removeWithUndo(id, "Dracula")
        d.commitPending()
        compare(a.downloads.count, n - 1)
        compare(d.count, n - 1)
    }

    function test_downloads_remove_all_confirm() {
        var a = app()
        a.selectTab(2)
        var d = a.currentStack.currentItem
        d.confirmRemoveAll()
        wait(300)
        var s = a.sheetHost.entries[0]
        verify(s, "confirm sheet")
        var ok = find(s, function (x) { return x.Accessible && x.Accessible.name === "Remove All" })
        verify(ok); verify(ok.height >= 48)
        mouseClick(ok)
        tryCompare(a.downloads, "count", 0)
        tryCompare(d, "count", 0)
    }

    function test_downloads_wifi_banner_and_retry() {
        var a = app()
        a.selectTab(2)
        var d = a.currentStack.currentItem
        compare(d.wifiWait, false)
        a.downloads.waitingForWifi = true
        compare(d.wifiWait, true)
        var banner = find(d, function (x) { return x.Accessible && x.Accessible.role === Accessible.AlertMessage && x.visible })
        verify(banner, "banner")
        a.downloads.model.setProperty(0, "status", "failed")
        a.downloads.revision++
        var retry = null
        waitForRendering(d.list)
        tryVerify(function () { retry = find(d.list, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Retry download") === 0 }); return retry !== null })
        tryVerify(function () { return retry.height >= 48 })
        mouseClick(retry)
        compare(a.downloads.stateOf(a.downloads.model.get(0).bookId), "queued")
    }

    function test_downloads_empty_state() {
        var a = app()
        a.selectTab(2)
        var d = a.currentStack.currentItem
        waitForRendering(d.list)
        a.emptyDownloads()
        compare(d.count, 0)
        var es = find(d, function (x) { return x.heading !== undefined && x.actionText !== undefined })
        verify(es && es.visible)
        es.action()
        compare(a.currentTab, "library")
    }

    // ------------------------------------------------------------------ Settings
    function test_settings_choice_updates_prefs() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var row = find(st, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Skip back") === 0 })
        verify(row, "skip back row")
        verify(row.height >= 48)
        row.clicked()
        wait(300)
        var s = a.sheetHost.entries[0]
        verify(s, "choice sheet")
        var r30 = find(s, function (x) { return x.Accessible && x.Accessible.name === "30 seconds" })
        verify(r30)
        mouseClick(r30)
        compare(a.prefs.skipBack, 30)
        tryVerify(function () { return a.sheetHost.entries.length === 0 })
    }

    function test_settings_sound_presets() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var list = find(st, function (x) { return x.objectName === "soundPresets" })
        verify(list, "Sound presets in Settings > Playback")
        var car = find(list, function (x) { return x.objectName === "eqPreset_car" })
        verify(car && car.height >= 48, "Car row, touch sized")
        verify(car.Accessible.name.indexOf("Car, ") === 0, "reads name and description")
        compare(a.player.eqPreset, "off")
        car.clicked()
        compare(a.player.eqPreset, "car")
        a.player.eqSupported = false
        verify(!list.visible, "hidden where the output has no EQ")
    }

    function test_settings_switch_rows() {
        var a = app()
        a.selectTab(3)
        waitForRendering(a.contentItem, 3000)   // the page is long: let the layout settle before clicking a row
        var st = a.currentStack.currentItem
        var sw = find(st, function (x) { return x.Accessible && x.Accessible.role === Accessible.CheckBox && x.Accessible.name.indexOf("Pause when headphones") === 0 })
        verify(sw)
        st.flick.contentY = Math.max(0, sw.mapToItem(st.flick.contentItem, 0, 0).y - 300)   // the Sync rows above push it down: scroll it into view
        wait(50)
        compare(a.prefs.pauseOnUnplug, true)
        mouseClick(sw)
        compare(a.prefs.pauseOnUnplug, false)
        compare(sw.on, false)
        mouseClick(sw)
        compare(a.prefs.pauseOnUnplug, true)
    }

    // the rows that used to say "saved now, applied later" reach the backend objects
    function test_settings_reach_the_backend() {
        var a = app()
        tryCompare(a.player, "headsetMode", "skip")                  // Prefs default pushed on start
        compare(a.player.skipBackSec, 15); compare(a.player.skipForwardSec, 30)
        compare(a.player.pauseOnUnplug, true); compare(a.downloads.wifiOnly, true)
        a.prefs.headsetButtons = "chapter"; tryCompare(a.player, "headsetMode", "chapter")
        a.prefs.pauseOnUnplug = false; tryCompare(a.player, "pauseOnUnplug", false)
        a.prefs.skipForward = 45; tryCompare(a.player, "skipForwardSec", 45)
        a.prefs.skipBack = 10; tryCompare(a.player, "skipBackSec", 10)
        a.prefs.defaultRate = 1.25; tryCompare(a.player, "defaultRate", 1.25)
        a.prefs.sleepMinutes = 45; tryCompare(a.player, "defaultSleepMinutes", 45)
        a.prefs.sleepMinutes = 0; wait(50); compare(a.player.defaultSleepMinutes, 45)       // "end of chapter" is not a minutes value
        a.prefs.wifiOnly = false; tryCompare(a.downloads, "wifiOnly", false)
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var notes = find(st, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("later update") >= 0 })
        compare(notes, null)
    }

    function test_settings_battery_row_opens_app_info() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var row = find(st, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Open system settings for Oriel") === 0 })
        verify(row, "battery row")
        compare(row.tappable, true)
        compare(a.platform.appInfoOpened, 0)
        row.clicked()
        compare(a.platform.appInfoOpened, 1)
        a.platform.canOpenAppInfo = false
        compare(row.tappable, false)
    }

    function test_settings_about_shows_version() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var row = find(st, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Version, ") === 0 })
        verify(row, "version row")
        compare(row.value, "Oriel 0.2.0")
        verify(row.note.indexOf("a1b2c3d") >= 0, "build id on the second line")
        compare(row.tappable, true)
        a.appInfo.buildId = ""
        verify(row.note.indexOf("Release build") === 0, "a release build has no hash")
    }

    function test_settings_sign_out_confirm() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var so = find(st, function (x) { return x.Accessible && x.Accessible.name === "Sign Out" })
        verify(so)
        so.clicked()
        wait(300)
        var ok = find(a.sheetHost.entries[0], function (x) { return x.Accessible && x.Accessible.name === "Sign Out" })
        verify(ok)
        mouseClick(ok)
        compare(a.session.loggedIn, false)
    }

    // U9: with changes waiting on the phone, sign-out offers "Sync now, then sign out" (and a plain sign out that says so)
    function signOutSheet(a) {
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var so = find(st, function (x) { return x.Accessible && x.Accessible.name.indexOf("Sign Out") === 0 })
        verify(so)
        so.clicked()
        wait(300)
        return a.sheetHost.entries[0]
    }
    // R2-22: changes held for another account are named in Settings, only when there are any
    function test_settings_names_held_queues_of_other_accounts() {
        var a = app()
        a.sync.heldQueues = []
        a.selectTab(3)
        var st = a.currentStack.currentItem
        wait(100)
        verify(!find(st, function (x) { return x.objectName === "heldQueueNote" }))
        a.sync.heldQueues = [{ label: "<b>al</b>@x.org", count: 3 }, { label: "", count: 1 }]
        wait(100)
        var notes = []
        walk(st, function (x) { if (x.objectName === "heldQueueNote") notes.push(x) })
        compare(notes.length, 2)
        compare(notes[0].text, "3 changes are waiting for <b>al</b>@x.org.")
        compare(notes[0].textFormat, Text.PlainText)
        compare(notes[1].text, "1 change is waiting for another account.")
    }
    function test_sign_out_clean_queue_keeps_the_plain_text() {
        var a = app()
        a.sync.pendingCount = 0
        var sh = signOutSheet(a)
        verify(sh.message.indexOf("already on the server") >= 0)
        compare(sh.alternateText, "")
        compare(sh.confirmText, "Sign Out")
    }
    function test_sign_out_pending_syncs_first_then_signs_out() {
        var a = app()
        a.sync.pendingCount = 3
        var sh = signOutSheet(a)
        verify(sh.message.indexOf("3 change") >= 0 && sh.message.indexOf("not reached the server") >= 0)
        verify(sh.message.indexOf("stay on this device") >= 0 && sh.message.indexOf("lost") < 0, "kept, not lost")
        compare(sh.confirmText, "Sync now, then sign out")
        compare(sh.alternateText, "Sign out without syncing")
        var ok = find(sh, function (x) { return x.Accessible && x.Accessible.name === "Sync now, then sign out" })
        mouseClick(ok)
        compare(a.sync.calls, 1)
        compare(a.session.loggedIn, true, "still signed in while the pass runs")
        a.sync.finish(true)
        compare(a.session.loggedIn, false)
    }
    function test_sign_out_pending_stays_signed_in_when_sync_fails() {
        var a = app()
        a.sync.pendingCount = 2
        var sh = signOutSheet(a)
        mouseClick(find(sh, function (x) { return x.Accessible && x.Accessible.name === "Sync now, then sign out" }))
        a.sync.finish(false, "Server unreachable")
        compare(a.session.loggedIn, true)
        var st = a.currentStack.currentItem
        verify(find(st, function (x) { return x.Accessible && x.Accessible.name.indexOf("Could not sync everything") >= 0 }), "the page says so")
    }
    function test_sign_out_pending_can_sign_out_anyway() {
        var a = app()
        a.sync.pendingCount = 1
        var sh = signOutSheet(a)
        mouseClick(find(sh, function (x) { return x.objectName === "confirmAlternate" }))
        compare(a.sync.calls, 0)
        compare(a.session.loggedIn, false)
    }

    function test_settings_licence_page_and_back() {
        var a = app()
        a.selectTab(3)
        var st = a.currentStack.currentItem
        var lic = find(st, function (x) { return x.Accessible && x.Accessible.name && x.Accessible.name.indexOf("Licence, MIT License") === 0 })
        verify(lic)
        lic.clicked()
        tryCompare(a.currentStack, "depth", 2)
        verify(a.handleBack())
        tryCompare(a.currentStack, "depth", 1)
    }

    // ------------------------------------------------------------------ Login
    // The saved address and user name reach the page after it is up (the core still restoring, or a failed restore): empty fields
    // are filled then; what the user typed stays.
    function test_login_fills_late_saved_address_and_user() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        verify(lp); compare(lp.visible, true)
        lp.serverText = ""; lp.userText = ""
        a.session.serverUrl = "https://late.example.com"
        a.session.username = "late-user"
        compare(lp.serverText, "https://late.example.com")
        compare(lp.userText, "late-user")
        lp.userText = "typed"
        a.session.username = "someone-else"
        compare(lp.userText, "typed", "typing is never replaced")
    }

    function test_login_page_shown_when_signed_out() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        verify(lp); compare(lp.visible, true)
        var mini = find(a.contentItem, function (x) { return x.skipForward !== undefined && x.openRequested !== undefined })
        compare(mini.visible, false, "no tabs and no MiniPlayer on the login page")
        a.session.loggedIn = true
        compare(lp.visible, false)
    }

    function test_login_http_warning_and_errors() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        lp.serverText = "https://abs.example.com"
        compare(lp.plainHttp, false)
        lp.serverText = "http://192.168.1.5:13378"
        compare(lp.plainHttp, true)
        lp.serverText = ""
        lp.submit(); compare(lp.shownError, "Enter the address of your server.")
        lp.serverText = "books.example.com"; lp.userText = ""
        lp.submit(); compare(lp.shownError, "Enter your username.", "no scheme is fine: Session adds https://")
        lp.serverText = "https://books.example.com"; lp.userText = ""
        lp.submit(); compare(lp.shownError, "Enter your username.")
        lp.userText = "me"; lp.passText = ""
        lp.submit(); compare(lp.shownError, "Enter your password.")
        var urlField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Server address" && x.inputMethodHints !== undefined })
        verify(urlField)
        verify(urlField.inputMethodHints & Qt.ImhUrlCharactersOnly)
        verify(urlField.inputMethodHints & Qt.ImhNoAutoUppercase)
        verify(urlField.inputMethodHints & Qt.ImhNoPredictiveText, "no composing text in the address")
        verify(urlField.height >= 48)
        // no composing (preedit) text where the IME scrambled characters: user name and password too
        var userField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Username" && x.inputMethodHints !== undefined })
        var passField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Password" && x.inputMethodHints !== undefined })
        verify(userField && passField)
        verify(userField.inputMethodHints & Qt.ImhNoPredictiveText)
        verify(userField.inputMethodHints & Qt.ImhNoAutoUppercase)
        verify(passField.inputMethodHints & Qt.ImhNoPredictiveText)
        verify(passField.inputMethodHints & Qt.ImhSensitiveData)
        compare(passField.echoMode, TextInput.Password)
    }

    // A keyboard that reports itself visible with an empty or oversized rectangle (Android after Sign Out) must not squeeze
    // the form away: the page used to paint blank with the keyboard strip missing.
    function test_login_survives_a_bogus_keyboard_rectangle() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        verify(lp); verify(lp.height > 300)
        lp.imVisibleOverride = true
        lp.keyboardRectOverride = { x: 0, y: 0, width: lp.width, height: 5000 }     // covers everything
        verify(lp.keyboardOverlap <= lp.height * 0.55 + 0.5, "overlap capped at 55%: " + lp.keyboardOverlap)
        lp.keyboardRectOverride = { x: 0, y: 0, width: 0, height: 0 }               // visible but empty
        compare(lp.keyboardOverlap, 0)
        var bottom = lp.mapToGlobal(0, lp.height).y
        lp.keyboardRectOverride = { x: 0, y: bottom - 200, width: lp.width, height: 200 }   // a normal keyboard
        compare(lp.keyboardOverlap, 200)
        lp.imVisibleOverride = false
        compare(lp.keyboardOverlap, 0)
        lp.imVisibleOverride = null; lp.keyboardRectOverride = null
    }

    // Signing in must leave no text field focused: the keyboard popped up over Home afterwards.
    function test_login_releases_focus_when_signed_in() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        var userField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Username" && x.inputMethodHints !== undefined })
        userField.forceActiveFocus()
        verify(userField.focus, "focused before sign-in")
        a.session.loggedIn = true
        compare(lp.visible, false)
        verify(!userField.focus && !userField.activeFocus, "no field keeps the focus behind Home")
    }

    // At launch the login page is up while the saved session is restored; it must not raise the keyboard for that blink.
    function test_login_takes_no_focus_if_the_session_restores_first() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        var urlField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Server address" && x.inputMethodHints !== undefined })
        var userField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Username" && x.inputMethodHints !== undefined })
        var passField = find(lp, function (x) { return x.Accessible && x.Accessible.name === "Password" && x.inputMethodHints !== undefined })
        verify(!urlField.focus && !userField.focus && !passField.focus, "no field is focused the moment the page shows")
        a.session.loggedIn = true                    // the session came back before the pause was over
        wait(1100)
        verify(!urlField.focus && !userField.focus && !passField.focus, "still nothing focused behind Home")
        a.session.loggedIn = false                   // signed out: now the page does take the focus
        tryVerify(function () { return urlField.focus || userField.focus || passField.focus }, 3000)
        // an empty address gets the focus first, even when the session only learns its address after the page was shown
        lp.serverText = ""; lp.userText = ""
        userField.focus = false; urlField.focus = false; passField.focus = false
        lp.fill()
        tryVerify(function () { return urlField.focus || userField.focus || passField.focus }, 3000)
        verify(urlField.focus || urlField.text.length > 0, "address field first, or filled from the session")
    }

    // ------------------------------------------------------------------ Remote access (Cloudflare Access), 360 dp
    function named(root, name) { return find(root, function (x) { return x.Accessible && x.Accessible.name === name && x.visible }) }

    function test_remote_access_section_on_the_phone_login() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        var form = find(lp, function (x) { return x.commitIfFilled !== undefined })
        verify(form, "the sign-in page has the Remote access section")
        compare(form.touch, true)
        compare(form.tokenOnly, true, "step 1 only has the Cloudflare token fields; the gateway is step 2")
        compare(lp.advanced, false, "collapsed until asked for")
        verify(!named(form, "Cloudflare Access Client ID"), "fields hidden while collapsed")
        named(lp, "Advanced: Cloudflare Access token").clicked()
        compare(lp.advanced, true)
        verify(!named(form, "Request access from the gateway"), "no gateway panel on step 1")
        var id = named(form, "Cloudflare Access Client ID"), secret = named(form, "Cloudflare Access Client Secret")
        verify(id && secret)
        verify(id.height >= 56 && secret.height >= 56, "touch-size fields")
        verify(secret.echoMode === TextInput.Password, "the secret is masked")
        waitForRendering(a.contentItem, 2000)
        verify(form.width <= 360 && id.mapToItem(null, id.width, 0).x <= 360, "fits a 360 dp phone: " + form.width + " / " + id.mapToItem(null, id.width, 0).x)
        var paste = named(form, "Paste the access token from the clipboard and save it")
        verify(paste && paste.height >= 48, "one-tap clipboard import is there")
        var save = named(form, "Save the access token")
        verify(save && !save.enabled, "nothing to save yet")

        id.text = "just-an-id"; save = named(form, "Save the access token"); verify(save.enabled)
        save.clicked()
        verify(a.session.remoteAccessError.length > 0)
        compare(a.session.remoteAccessConfigured, false)
        verify(find(form, function (x) { return x.Accessible && x.Accessible.role === Accessible.AlertMessage && x.visible }), "the reason is shown")

        id.text = "0a1b2c3d4e5f.access:the-secret"; secret.text = ""
        named(form, "Save the access token").clicked()
        compare(a.session.remoteAccessConfigured, true)
        compare(a.session.remoteAccessHint, "4e5f")
        compare(id.text, ""); compare(secret.text, "", "the secret is not kept in the field")
        verify(named(form, "Remove the access token"), "clear is offered once configured")
        named(form, "Remove the access token").clicked()
        compare(a.session.remoteAccessConfigured, false)
    }

    function test_remote_access_refusal_opens_the_section_and_shows_one_line() {
        var a = app()
        a.session.loggedIn = false
        var lp = find(a.contentItem, function (x) { return x.plainHttp !== undefined && x.submit !== undefined })
        var form = find(lp, function (x) { return x.commitIfFilled !== undefined })
        compare(lp.advanced, false)
        verify(!named(form, "Cloudflare Access Client ID"), "token fields hidden until asked for")
        a.session.remoteAccessBlocked = true
        compare(lp.advanced, true, "the gateway said no: the fix is shown")
        a.session.remoteAccessBlocked = false
        a.session.loggedIn = true
        a.session.remoteAccessBlocked = true
        var banner = find(a.contentItem, function (x) { return x.openRequested !== undefined && x.actionText === "Open Settings" })
        verify(banner); compare(banner.visible, true)
        compare(banner.Accessible.name, "Remote access token rejected or missing")
        var go = find(banner, function (x) { return x.text === "Open Settings" && x.clicked !== undefined })
        waitForRendering(a.contentItem, 2000)
        verify(go.height >= 48, "touch-size button, got " + go.height)
        go.clicked()
        compare(a.currentTab, "settings")
        a.session.remoteAccessBlocked = false
        compare(banner.visible, false)
    }

    function test_desktop_theme_unchanged_after_mobile_window_goes() {
        var a = app()
        compare(Theme.useTokens, true)
        a.destroy()
        wait(50)
        compare(Theme.useTokens, Qt.platform.os === "android" || Qt.platform.os === "ios")
        compare(Theme.fontScale, 1.0)
    }

    function test_phone_restore_splash_no_sign_in_flash() {
        var a = app(), s = a.session
        s.loggedIn = false
        s.ready = false
        a.splash.escapeDelay = 50
        compare(a.restoring, true)
        compare(a.splash.visible, true)
        var lp = find(a.contentItem, function (x) { return x.submit !== undefined && x.serverText !== undefined })
        verify(lp, "login page found")
        compare(lp.visible, false, "no sign-in flash while the session is restored")
        compare(a.splash.escapeShown, false)
        tryCompare(a.splash, "escapeShown", true)
        var off = find(a.splash, function (x) { return x.objectName === "splashContinueOffline" })
        compare(off.visible, true)
        off.clicked()
        compare(a.loggedIn, true, "cached library without a session")
        compare(a.splash.visible, false)
        s.ready = true
        compare(a.offlineMode, false)
        compare(lp.visible, true, "restore decided: not signed in")
    }

    function test_phone_restore_ceiling_shows_sign_in_with_message() {
        var a = app(), s = a.session
        s.loggedIn = false
        a.restoreCeilingMs = 60
        s.ready = false
        compare(a.splash.visible, true)
        tryCompare(a.splash, "visible", false)
        var note = find(a.contentItem, function (x) { return x.objectName === "restoreGaveUpNote" })
        verify(note); compare(note.visible, true)
        s.ready = true
        compare(note.visible, false)
    }
}
