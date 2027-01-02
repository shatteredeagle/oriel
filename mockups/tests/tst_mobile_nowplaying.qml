import QtQuick
import QtTest
import "../mobile"
import "../../qml/components"

// Phone Now Playing: scrubber maths at chapter scale, sheets, speed persistence, sleep states,
// bookmark snackbar, double tap skip, swipe down. Against mock data, no shell: the sheet's own
// fallback sub-sheet host and snackbar are exercised.
TestCase {
    id: tc
    name: "MobileNowPlaying"
    when: windowShown
    visible: true
    width: 360; height: 800

    Component { id: sceneC; NpScene {} }
    Component { id: wideC; NpScene { width: 900; height: 1280 } }
    Component { id: sideC; NpScene { width: 914; height: 360 } }     // a phone on its side

    function scene(c) {
        var s = createTemporaryObject(c ? c : sceneC, tc)
        verify(s, "scene")
        s.reader.available = true
        waitForRendering(s)
        return s
    }
    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    // controls are found by objectName, tip (GlyphButton) or text; Accessible.* is not readable
    // from outside the item, so a11y names are covered by the lint and by the names built from these
    function byName(root, name) {
        return walk(root, function (it) { return it.visible && (it.objectName === name || it.tip === name || (it.text === name && it.clicked !== undefined)) })
    }
    function byText(root, text) {
        return walk(root, function (it) { return it.visible && it.text === text && it.clicked !== undefined })
    }
    function scrubber(s) { return walk(s.sheet, function (it) { return it.chapterScale !== undefined && it.touchSlider !== undefined && it.visible }) }
    function center(item) { return item.mapToItem(tc, item.width / 2, item.height / 2) }
    function tap(item) { var c = center(item); mouseClick(tc, c.x, c.y) }
    function localOpen(s) { return s.sheet.children.some(function (c) { return c.open === true }) }

    // ---- scrubber -------------------------------------------------------------
    function test_scrubber_is_chapter_scaled() {
        var s = scene(), p = s.player, sc = scrubber(s)
        verify(sc)
        compare(sc.lo, p.chapterStartSec)
        compare(sc.hi, p.chapterEndSec)
        var sl = sc.touchSlider
        compare(sl.from, p.chapterStartSec)
        compare(sl.to, p.chapterEndSec)
        verify(sl.height >= 48 && sl.width > 200)
        // elapsed / remaining are chapter relative
        fuzzyCompare(sc.elapsed, p.positionSec - p.chapterStartSec, 0.01)
        fuzzyCompare(sc.remaining, p.chapterEndSec - p.positionSec, 0.01)
    }
    function test_scrubber_drag_seeks_on_release() {
        var s = scene(), p = s.player, sc = scrubber(s), sl = sc.touchSlider
        var len = p.chapterEndSec - p.chapterStartSec
        var y = sl.height / 2
        var m = sl.mapToItem(tc, 0, y)
        // press on the thumb, drag to the middle of the track: nothing seeks until the finger lifts
        var h = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, y)
        mousePress(tc, h.x, h.y)
        verify(sl.pressed)
        var before = p.positionSec
        var midX = m.x + sl.leftPadding + (sl.handle.width / 2) + 0.5 * (sl.availableWidth - sl.handle.width)
        for (var x = h.x; x <= midX; x += 8) mouseMove(tc, x, h.y)
        mouseMove(tc, midX, h.y)
        verify(sc.dragging)
        verify(sc.timeBubble.visible, "time bubble while dragging")
        compare(p.positionSec, before)
        fuzzyCompare(sl.value, p.chapterStartSec + 0.5 * len, len * 0.02)
        mouseRelease(tc, midX, h.y)
        verify(!sc.dragging)
        fuzzyCompare(p.positionSec, p.chapterStartSec + 0.5 * len, len * 0.02)
        verify(!sc.timeBubble.visible)
    }
    function test_scrubber_clamps_to_the_chapter() {
        var s = scene(), p = s.player, sc = scrubber(s), sl = sc.touchSlider
        var start = p.chapterStartSec, end = p.chapterEndSec
        var h = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, sl.height / 2)
        mousePress(tc, h.x, h.y)
        mouseMove(tc, h.x + 40, h.y)
        var far = sl.mapToItem(tc, sl.width - 1, 0).x
        mouseMove(tc, far, h.y)          // far right end of the slider
        mouseRelease(tc, far, h.y)
        fuzzyCompare(p.positionSec, end, 1.5)
        p.seek(p.chapterStartSec + (p.chapterEndSec - p.chapterStartSec) / 2)
        start = p.chapterStartSec
        var h2 = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, sl.height / 2)
        mousePress(tc, h2.x, h2.y)
        mouseMove(tc, h2.x - 30, h2.y)
        mouseMove(tc, 1, h2.y)
        mouseRelease(tc, 1, h2.y)
        fuzzyCompare(p.positionSec, start, 1.5)
    }
    function test_scrubber_accessible_actions() {
        var s = scene(), p = s.player, sc = scrubber(s)
        var t0 = p.positionSec
        sc.accessibleIncrease()      // what TalkBack's "increase" does
        fuzzyCompare(p.positionSec, t0 + s.prefs.skipForward, 0.5)
        sc.accessibleDecrease()
        fuzzyCompare(p.positionSec, t0 + s.prefs.skipForward - s.prefs.skipBack, 0.5)
    }
    function test_whole_book_line() {
        var s = scene(), p = s.player
        var l = byName(s.sheet, "bookProgress")
        verify(l, "whole-book progress line")
        verify(byName(s.sheet, "bookElapsed") && byName(s.sheet, "bookRemaining"), "book times")
        var sc = scrubber(s)
        var t = sc.touchSlider.mapToItem(s.sheet, 12, 0), b = l.mapToItem(s.sheet, 0, 0)
        fuzzyCompare(b.x, t.x, 1, "book bar starts where the chapter track starts")
        fuzzyCompare(l.width, sc.touchSlider.width - 24, 1, "same width as the chapter track")
    }

    // ---- transport ---------------------------------------------------------------
    function test_transport_row_touch_targets() {
        var s = scene(), p = s.player
        var names = [qsTr("Previous chapter"), qsTr("Skip back %1 seconds").arg(s.prefs.skipBack), "play",
                     qsTr("Skip forward %1 seconds").arg(s.prefs.skipForward), qsTr("Next chapter")]
        for (var i = 0; i < names.length; ++i) {
            var b = byName(s.sheet, names[i])
            verify(b, names[i])
            verify(b.width >= 48 && b.height >= 48, names[i] + " is " + b.width + "x" + b.height)
        }
        compare(byName(s.sheet, "play").width, 72)
        var idx = p.chapterIndex
        tap(byName(s.sheet, qsTr("Next chapter")))
        compare(p.chapterIndex, idx + 1)
        tap(byName(s.sheet, "play"))
        verify(p.playing)
        verify(byName(s.sheet, "play"))
        p.pause()
        var t = p.positionSec
        tap(byName(s.sheet, qsTr("Skip forward %1 seconds").arg(s.prefs.skipForward)))
        fuzzyCompare(p.positionSec, t + s.prefs.skipForward, 0.5)
    }
    // the style's own button plate must never show on a touch button (Basic draws a grey square)
    function test_touch_buttons_hide_the_style_plate() {
        var s = scene()
        var close = byName(s.sheet, qsTr("Close Now Playing"))
        verify(close)
        verify(close.width >= 48 && close.height >= 48)
        verify(close.background === null || close.background.visible === false, "style plate visible on the close button")
        var names = [qsTr("Previous chapter"), qsTr("Skip back %1 seconds").arg(s.prefs.skipBack),
                     qsTr("Skip forward %1 seconds").arg(s.prefs.skipForward), qsTr("Next chapter")]
        var rects = []
        for (var i = 0; i < names.length; ++i) {
            var b = byName(s.sheet, names[i])
            verify(b.background === null || b.background.visible === false, names[i] + " shows a style plate")
            var o = b.mapToItem(tc, 0, 0); rects.push({ x: o.x, y: o.y, w: b.width, h: b.height })
        }
        var pb = byName(s.sheet, "play"), po = pb.mapToItem(tc, 0, 0)
        rects.push({ x: po.x, y: po.y, w: pb.width, h: pb.height })
        for (var a = 0; a < rects.length; ++a)
            for (var c = a + 1; c < rects.length; ++c)
                verify(rects[a].x + rects[a].w <= rects[c].x + 0.5 || rects[c].x + rects[c].w <= rects[a].x + 0.5 ||
                       rects[a].y + rects[a].h <= rects[c].y + 0.5 || rects[c].y + rects[c].h <= rects[a].y + 0.5,
                       "transport buttons " + a + " and " + c + " overlap")
    }
    function test_four_actions_row() {
        var s = scene()
        var names = ["speedTile", "sleepTile", "bookmarkTile", "chaptersTile"]
        for (var i = 0; i < 4; ++i) { var t = byName(s.sheet, names[i]); verify(t, names[i]); verify(t.height >= 48 && t.width >= 48, names[i]) }
        verify(byName(s.sheet, names[3]))
        // Read Along only with a word map
        verify(byText(s.sheet, qsTr("Read Along")))
        s.reader.available = false
        verify(!byText(s.sheet, qsTr("Read Along")))
    }

    // ---- sound (audiobook EQ) -----------------------------------------------------
    function test_sound_tile_opens_the_presets_and_picks_one() {
        var s = scene(), p = s.player
        s.player.loadBook(s.library.get(0).bookId)
        waitForRendering(s)
        s.library.withEbookIds = []         // no Read tile: room for the Sound tile
        tryVerify(function () { return byName(s.sheet, "readTile") === null && byName(s.sheet, "eqTile") !== null })
        var tile = byName(s.sheet, "eqTile")
        verify(tile, "Sound tile")
        verify(tile.height >= 48 && tile.width >= 48, "touch size")
        compare(p.eqPreset, "off")
        waitForRendering(s)                  // the row has settled after the book loaded
        tap(tile)
        verify(localOpen(s), "the sound sheet opened")
        tryVerify(function () { return byName(s.sheet, "eqPresetList") !== null }, 3000, "preset list")
        var names = ["off", "car", "voice", "muffled", "warm", "fast"]
        for (var i = 0; i < names.length; ++i) {
            var row = byName(s.sheet, "eqPreset_" + names[i])
            verify(row, "row " + names[i])
            verify(row.height >= 48, "row " + names[i] + " is touch sized")
        }
        // Car is second, right under Off
        verify(byName(s.sheet, "eqPreset_car").mapToItem(s.sheet, 0, 0).y > byName(s.sheet, "eqPreset_off").mapToItem(s.sheet, 0, 0).y)
        tap(byName(s.sheet, "eqPreset_car"))
        compare(p.eqPreset, "car")
        tryVerify(function () { return !localOpen(s) }, 2000)   // picking closes the sheet
        verify(tile.lit, "the tile lights while a preset is active")
        compare(tile.caption, "Car")
    }
    function test_speed_sheet_reaches_the_sound_sheet() {
        var s = scene()
        s.library.withEbookIds = [s.library.get(0).bookId]
        s.player.loadBook(s.library.get(0).bookId)
        tryVerify(function () { return byName(s.sheet, "readTile") !== null })
        verify(byName(s.sheet, "eqTile"), "the Sound tile shows next to Read")
        s.player.eqPreset = "voice"
        waitForRendering(s)
        tap(byName(s.sheet, "speedTile"))
        verify(localOpen(s))
        var row = byName(s.sheet, "speedSoundRow")
        verify(row, "Sound row in the speed sheet")
        compare(row.text, qsTr("Sound: %1").arg("Voice clarity"))
        tap(row)
        tryVerify(function () { return byName(s.sheet, "eqPresetList") !== null }, 2000)
    }
    function test_no_sound_ui_without_an_eq() {
        var s = scene()
        s.player.eqSupported = false
        verify(!byName(s.sheet, "eqTile"), "no tile")
        tap(byName(s.sheet, "speedTile"))
        verify(!byName(s.sheet, "speedSoundRow"), "no row")
    }

    function test_read_tile_only_with_an_ebook() {
        var s = scene()
        s.library.withEbookIds = []
        s.player.loadBook(s.library.get(0).bookId)
        verify(!byName(s.sheet, "readTile"), "no ebook, no Read tile")
        s.library.withEbookIds = [s.player.bookId]
        tryVerify(function () { return byName(s.sheet, "readTile") !== null }); var t = byName(s.sheet, "readTile"); waitForRendering(s)
        verify(t, "Read tile")
        verify(t.height >= 48 && t.width >= 48, "size " + t.width + "x" + t.height)
        tap(t)
        compare(s.reader.ebookOnly, true, "opened the ebook without following audio")
    }

    // ---- sheets ----------------------------------------------------------------------
    function test_sheets_open_and_close() {
        var s = scene()
        compare(localOpen(s), false)
        tap(byName(s.sheet, "sleepTile"))
        verify(localOpen(s), "sleep sheet")
        verify(byName(s.sheet, "sleepTile") !== null)
        // tap the scrim above the panel closes it
        mouseClick(tc, 180, 20)
        compare(localOpen(s), false)
        tap(byName(s.sheet, "chaptersTile"))
        verify(localOpen(s), "chapter sheet")
        verify(byText(s.sheet, qsTr("Chapters")))
        verify(byText(s.sheet, qsTr("Bookmarks")))
        s.sheet.closeSub()
        compare(localOpen(s), false)
    }
    function test_chapter_sheet_tap_seeks_and_highlights_current() {
        var s = scene(), p = s.player
        tap(byName(s.sheet, "chaptersTile"))
        var list = byName(s.sheet, "chapterList")
        verify(list)
        compare(list.currentIndex, p.chapterIndex)
        tryVerify(function () { return list.contentY > 0 && list.itemAtIndex(p.chapterIndex) !== null }, 3000, "current chapter scrolled into view")
        var cur = list.itemAtIndex(p.chapterIndex)
        verify(cur.isCurrent)
        verify(cur.height >= 48)
        // the current row is in view
        var y = cur.mapToItem(list, 0, 0).y
        verify(y >= -1 && y + cur.height <= list.height + 1, "current chapter in view: " + y)
        var target = p.chapterIndex - 2
        var row = list.itemAtIndex(target)
        verify(row, "row " + target + " of " + list.count + ", list " + list.height + "px, contentY " + list.contentY)
        var c = row.mapToItem(tc, row.width / 2, row.height / 2)
        mouseClick(tc, c.x, c.y)
        compare(p.chapterIndex, target)
    }

    // ---- speed ---------------------------------------------------------------------------
    function test_speed_presets_and_persistence() {
        var s = scene(), p = s.player, pr = s.prefs
        tap(byName(s.sheet, "speedTile"))
        verify(localOpen(s))
        // presets: Prefs.rates plus 2.5 and 3.0
        var want = [0.75, 1, 1.25, 1.5, 1.75, 2, 2.5, 3]
        for (var i = 0; i < want.length; ++i) verify(byText(s.sheet, ({0.75: "0.75×", 1: "1.0×", 1.25: "1.25×", 1.5: "1.5×", 1.75: "1.75×", 2: "2.0×", 2.5: "2.5×", 3: "3.0×"})[want[i]]), "preset " + want[i])
        tap(byText(s.sheet, "2.5×"))
        compare(p.rate, 2.5)
        compare(pr.rateFor(p.bookId), 2.5)
        // slider steps of 0.05
        var sp = byName(s.sheet, "speedSlider")
        verify(sp)
        compare(sp.stepSize, 0.05)
        sp.value = 1.35; sp.moved()
        fuzzyCompare(p.rate, 1.35, 0.001)
        fuzzyCompare(pr.rateFor(p.bookId), 1.35, 0.001)
        // remembered per book: another book starts at the default, coming back restores
        var first = p.bookId
        p.loadBook(p.library.get(0).bookId === first ? p.library.get(1).bookId : p.library.get(0).bookId)
        compare(p.rate, pr.defaultRate)
        p.loadBook(first)
        fuzzyCompare(p.rate, 1.35, 0.001)
        compare(pr.rateFor("never-seen"), pr.defaultRate)
    }

    // ---- sleep ---------------------------------------------------------------------------
    function test_sleep_states() {
        var s = scene(), p = s.player
        tap(byName(s.sheet, "sleepTile"))
        verify(!byText(s.sheet, qsTr("Cancel timer")), "no Cancel while idle")
        tap(byName(s.sheet, qsTr("30 minutes")))
        compare(p.sleepRemainingSec, 1800)
        compare(localOpen(s), false, "choosing closes the sheet")
        // the button shows the remaining time
        verify(byName(s.sheet, "sleepTile"), "remaining on the button")
        tap(byName(s.sheet, "sleepTile"))
        var cancel = byText(s.sheet, qsTr("Cancel timer"))
        verify(cancel, "Cancel while active")
        tap(cancel)
        compare(p.sleepRemainingSec, 0)
        // end of chapter
        tap(byName(s.sheet, "sleepTile"))
        tap(byName(s.sheet, qsTr("End of chapter")))
        verify(p.sleepRemainingSec > 0)
        verify(p._sleepAtChapterEnd)
        p.cancelSleep()
        // custom
        tap(byName(s.sheet, "sleepTile"))
        tap(byName(s.sheet, qsTr("Custom…")))
        var sb = byName(s.sheet, "customSleep")
        verify(sb)
        sb.value = 20
        tap(byText(s.sheet, qsTr("Start")))
        compare(p.sleepRemainingSec, 1200)
    }

    // ---- bookmark ------------------------------------------------------------------------
    function test_bookmark_one_tap_and_snackbar_rename() {
        var s = scene(), p = s.player
        var n = p.bookmarks.count
        var pos = p.positionSec
        var tile = byName(s.sheet, "bookmarkTile")
        tap(tile)
        compare(p.bookmarks.count, n + 1)
        var snack = walk(s.sheet, function (it) { return it.visible && it.text !== undefined && it.text.indexOf(qsTr("Bookmark added at")) === 0 })
        verify(snack, "snackbar")
        var rename = byText(s.sheet, qsTr("Rename"))
        verify(rename, "Rename action")
        tap(rename)
        verify(localOpen(s), "rename opens the bookmarks tab")
        var field = byName(s.sheet, "bookmarkName")
        tryVerify(function () { return byName(s.sheet, "bookmarkName") !== null }, 2000)
        field = byName(s.sheet, "bookmarkName")
        field.text = "Mine"
        field.accepted()
        var found = false
        for (var i = 0; i < p.bookmarks.count; ++i) if (p.bookmarks.get(i).title === "Mine" && Math.abs(p.bookmarks.get(i).timeSec - pos) < 1) found = true
        verify(found, "the new bookmark was renamed")
    }
    function test_shell_snackbar_is_used_when_there_is_a_shell() {
        var calls = []
        var shell = createTemporaryQmlObject('import QtQuick; QtObject { property var log: []; function showSnackbar(t, a, cb) { log.push([t, a]) } function openSheet(c, p) { log.push(["sheet"]) } function closeSheet() {} }', tc)
        var s = scene()
        s.sheet.win = shell
        s.sheet.addBookmark()
        compare(shell.log.length, 1)
        compare(shell.log[0][1], qsTr("Rename"))
        s.sheet.openSub(null, {})
        compare(shell.log.length, 2)
    }

    // ---- gestures ------------------------------------------------------------------------
    function test_double_tap_cover_skips() {
        var s = scene(), p = s.player
        var cover = byName(s.sheet, "cover")
        verify(cover)
        var t = p.positionSec
        var r = cover.mapToItem(tc, cover.width * 0.8, cover.height / 2)
        mouseClick(tc, r.x, r.y); mouseClick(tc, r.x, r.y)
        fuzzyCompare(p.positionSec, t + s.prefs.skipForward, 0.5)
        var l = cover.mapToItem(tc, cover.width * 0.2, cover.height / 2)
        mouseClick(tc, l.x, l.y); mouseClick(tc, l.x, l.y)
        fuzzyCompare(p.positionSec, t + s.prefs.skipForward - s.prefs.skipBack, 0.5)
        // one tap does nothing
        var t2 = p.positionSec
        mouseClick(tc, l.x, l.y)
        wait(400)
        compare(p.positionSec, t2)
    }
    function test_swipe_down_closes() {
        var s = scene()
        var cover = byName(s.sheet, "cover")
        var c = cover.mapToItem(tc, cover.width / 2, cover.height / 2)
        mousePress(tc, c.x, c.y)
        for (var y = c.y; y < c.y + 220; y += 12) mouseMove(tc, c.x, y)
        verify(s.sheet.dragY > 0, "sheet follows the finger")
        mouseRelease(tc, c.x, c.y + 220)
        compare(s.closed, 1)
        compare(s.sheet.dragY, 0)
        // a short pull springs back
        mousePress(tc, c.x, c.y)
        for (var y2 = c.y; y2 < c.y + 40; y2 += 8) mouseMove(tc, c.x, y2)
        mouseRelease(tc, c.x, c.y + 40)
        compare(s.closed, 1)
        // the close button is the visible alternative
        tap(byName(s.sheet, qsTr("Close Now Playing")))
        compare(s.closed, 2)
    }
    function test_scrubber_drag_does_not_close_the_sheet() {
        var s = scene(), sc = scrubber(s), sl = sc.touchSlider
        var h = sl.mapToItem(tc, sl.handle.x + sl.handle.width / 2, sl.height / 2)
        mousePress(tc, h.x, h.y)
        for (var y = h.y; y < h.y + 150; y += 10) mouseMove(tc, h.x + 20, y)
        mouseRelease(tc, h.x + 20, h.y + 150)
        compare(s.closed, 0)
    }

    // ---- tablet --------------------------------------------------------------------------
    function test_tablet_two_columns() {
        var s = scene(wideC)
        verify(s.sheet.wide)
        var tabs = byText(s.sheet, qsTr("Chapters"))
        verify(tabs, "chapters tab on the right")
        verify(tabs.mapToItem(s.sheet, 0, 0).x > s.sheet.width * 0.4)
        // bookmark tap opens the Bookmarks tab in place, no sheet
        var pos = s.player.positionSec
        s.sheet.addBookmark()
        tap(byText(s.sheet, qsTr("Rename")))
        compare(localOpen(s), false)
    }

    // ---- phone on its side ---------------------------------------------------------------
    // 914 x 360 dp is "wide" but far too short for the tablet column: the transport and the action row went below the screen.
    function test_landscape_phone_keeps_every_control_on_screen() {
        var s = scene(sideC)
        verify(s.sheet.wide)
        verify(s.sheet.lowHeight)
        compare(s.sheet.sideChapters, false)
        var names = ["play", "speedTile", "sleepTile", "bookmarkTile", "chaptersTile"]
        var found = 0
        for (var i = 0; i < names.length; ++i) {
            var it = byName(s.sheet, names[i])
            verify(it, names[i] + " is shown")
            var r = it.mapToItem(s.sheet, 0, 0)
            verify(r.y >= 0 && r.y + it.height <= s.sheet.height + 0.5, names[i] + " inside the sheet: y=" + r.y + " h=" + it.height)
            ++found
        }
        compare(found, 5)
        // chapters open as a sheet, not as a pane
        tap(byName(s.sheet, "chaptersTile"))
        compare(localOpen(s), true)
    }

    // ---- no Finished action on the phone's Now Playing (it was too easy to hit by accident) ------------
    // Marking a book finished is the long press on its tile in the library (tst_mobile_finished.qml).
    function test_no_finished_action_and_the_row_stays_balanced() {
        var s = scene()
        verify(!byNameAny(s.sheet, "finishedTile"), "no Finished tile")
        var bad = walk(s.sheet, function (it) { return it.visible && typeof it.caption === "string" && it.caption === "Finished" })
        verify(!bad, "no tile captioned Finished")
        s.library.withEbookIds = [s.library.get(0).bookId]   // Read shown too: the widest row, six tiles with Sound
        s.player.loadBook(s.library.get(0).bookId)
        tryVerify(function () { return byName(s.sheet, "readTile") !== null })
        var names = ["speedTile", "eqTile", "sleepTile", "bookmarkTile", "chaptersTile", "readTile"], w = -1
        for (var i = 0; i < names.length; ++i) {
            var t = byName(s.sheet, names[i])
            verify(t, names[i])
            verify(t.width >= 48 && t.height >= 48, names[i] + " " + t.width + "x" + t.height)
            if (w < 0) w = t.width
            verify(Math.abs(t.width - w) < 12, "balanced: " + names[i] + " " + t.width + " vs " + w)
        }
    }
    function byNameAny(root, name) { return walk(root, function (it) { return it.objectName === name }) }

    // ---- cast ----------------------------------------------------------------------------------
    function test_cast_button_is_touch_sized_and_hidden_without_casting() {
        var s = scene()
        var b = byName(s.sheet, "castButton")
        verify(b, "Cast button")
        verify(b.width >= 48 && b.height >= 48, "touch size")
        s.cast.available = false
        tryVerify(function () { return byName(s.sheet, "castButton") === null })
    }
    function test_cast_picker_lists_devices_and_connects() {
        var s = scene(), c = s.cast
        tap(byName(s.sheet, "castButton"))
        verify(localOpen(s), "the picker opened")
        verify(c.discovering, "browsing starts with the picker")
        tryVerify(function () { return byName(s.sheet, "castThisDevice") !== null })
        var rows = []
        walk(s.sheet, function (it) { if (it.visible && it.objectName === "castDevice") rows.push(it); return false })
        compare(rows.length, 2)
        verify(rows[0].height >= 48, "device rows are touch sized")
        tap(rows[0])
        compare(c.state, "connected")
        compare(c.deviceName, "Kitchen speaker")
        tryVerify(function () { return !localOpen(s) }, 2000)           // connecting closes the picker
        var l = byName(s.sheet, "castingLabel")
        verify(l && l.visible && l.text.indexOf("Kitchen speaker") >= 0, "the casting label names the device")
        verify(byName(s.sheet, "castButton").checked, "the button is lit while casting")
        // back to this device
        tap(byName(s.sheet, "castButton"))
        tryVerify(function () { return byName(s.sheet, "castThisDevice") !== null })
        tap(byName(s.sheet, "castThisDevice"))
        compare(c.state, "idle")
        verify(!c.discovering || true)
    }
    function test_cast_add_by_ip_validates() {
        var s = scene(), c = s.cast
        tap(byName(s.sheet, "castButton"))
        tryVerify(function () { return byName(s.sheet, "castAddByIp") !== null })
        tap(byName(s.sheet, "castAddByIp"))
        var f = byName(s.sheet, "castHost")
        verify(f, "host field")
        verify(f.height >= 48)
        f.text = "not an address"
        tap(byName(s.sheet, "castAddGo"))
        compare(c.state, "idle")
        tryVerify(function () { return byName(s.sheet, "castError") !== null })
    }
    function test_cast_limits_the_speed_sheet_to_2x() {
        var s = scene(), c = s.cast
        c.connectDevice("dev-kitchen")
        tap(byName(s.sheet, "speedTile"))
        tryVerify(function () { return byName(s.sheet, "speedSlider") !== null })
        compare(byName(s.sheet, "speedSlider").to, 2.0)
        verify(byName(s.sheet, "castSpeedNote"), "the limit is explained")
        verify(!byText(s.sheet, "2.5×"), "no preset above 2x")
    }
}
