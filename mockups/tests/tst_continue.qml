import QtQuick
import QtQuick.Controls
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// Continue between listening and reading, against the mocks: Listen parks the book where the user stopped reading (paused, with an
// Undo snackbar), Read opens where the user stopped listening (with an Undo snackbar), neither moves a book that is playing or a
// reader the user has used, a failed conversion falls back to the old behaviour, and the Settings switch (phone and desktop).
TestCase {
    id: tc
    name: "Continue"
    when: windowShown

    Component { id: phoneC; MockMobileMain {} }
    Component { id: deskC; MockMain {} }

    function phone() {
        var a = createTemporaryObject(phoneC, null)
        verify(a, "phone app")
        a.width = 360; a.height = 800
        tryCompare(a, "tabIndex", 0)
        waitForRendering(a.contentItem, 3000)
        setup(a)
        return a
    }
    function desktop() {
        var a = createTemporaryObject(deskC, null)
        verify(a, "desktop app")
        a.width = 1000; a.height = 700
        setup(a)
        return a
    }
    // Pride and Prejudice has an ebook beside its audio (a merged title); the reader has an ebook sync server
    function setup(a) {
        a.library.withEbookIds = [bid(a, "Pride")]
        a.library.companionIds = ({})
        a.reader.saveServer("http://bridge.local", "me", "pw")
        a.cross.enabled = true
        a.cross.answer = { winner: "ebook", convert: true, margin: 3600000, audioSec: 100, ebookLocation: "epubcfi(/6/10!/4/2/1:5)", reason: "ebook-newer" }
        a.reader.convertAnswer = { ok: true, sec: 5000, cfi: "epubcfi(/6/6!/4/2/1:0)", chapter: "Chapter 7" }
        a.player.stop && a.player.stop()
    }
    function bid(a, prefix) {
        for (var i = 0; i < a.library.count; ++i) if (a.library.get(i).title.indexOf(prefix) === 0) return a.library.get(i).bookId
        return ""
    }
    function walk(item, fn) {
        if (fn(item)) return item
        for (var i = 0; i < item.children.length; ++i) { var r = walk(item.children[i], fn); if (r) return r }
        return null
    }
    function byName(root, name) { return walk(root, function (it) { return it.visible && it.objectName === name }) }
    function find(item, pred) { return walk(item, pred) }

    // ------------------------------------------------------------------ Listen (phone)
    function test_listen_resumes_from_the_reading_position_paused_with_undo() {
        var a = phone(), id = bid(a, "Pride")
        a.continuity.listen(id, true, 1.0)
        tryCompare(a.player, "bookId", id)
        tryCompare(a.player, "adoptions", 1)
        compare(a.player.positionSec, 5000)
        compare(a.player.playing, false, "the book is parked, not playing")
        tryCompare(a.snackbar, "shown", true)
        compare(a.snackbar.text, "Resumed from where you stopped reading (Chapter 7)")
        compare(a.snackbar.actionText, "Undo")
        compare(a.reader.conversions.length, 1)
        compare(a.reader.conversions[0].toAudio, true)
        compare(a.reader.conversions[0].cfi, "epubcfi(/6/10!/4/2/1:5)")
        var own = a.player._restore
        a.snackbar.callback()                                  // Undo
        compare(a.player.positionSec, own)
        compare(a.cross.declines.length, 1)
        compare(a.cross.declines[0].winner, "ebook")
        compare(a.cross.declines[0].id, id)
    }
    function test_listen_when_the_audio_is_newest_changes_nothing() {
        var a = phone(), id = bid(a, "Pride")
        a.cross.answer = { winner: "audio", convert: true, margin: 1, audioSec: 10, ebookLocation: "x", reason: "audio-newer" }
        a.continuity.listen(id, true, 1.0)
        tryCompare(a.player, "playing", true)
        compare(a.player.bookId, id)
        compare(a.player.adoptions, 0)
        compare(a.reader.conversions.length, 0)
        compare(a.snackbar.shown, false)
    }
    function test_a_failed_conversion_falls_back_to_playing() {
        var a = phone(), id = bid(a, "Pride")
        a.reader.convertAnswer = { ok: false, reason: "gap" }
        a.continuity.listen(id, true, 1.0)
        tryCompare(a.player, "playing", true)
        compare(a.player.bookId, id)
        compare(a.player.adoptions, 0)
        compare(a.snackbar.shown, false)
    }
    function test_a_slow_conversion_times_out_and_plays_and_the_late_answer_is_ignored() {
        var a = phone(), id = bid(a, "Pride")
        a.reader.convertManually = true
        a.continuity.timeoutMs = 300
        a.continuity.listen(id, true, 1.0)
        tryCompare(a.player, "playing", true, 3000)
        a.reader.answerConversion(a.reader.conversions[0].token)    // too late
        wait(300)
        compare(a.player.adoptions, 0)
        compare(a.snackbar.shown, false)
    }
    function test_a_playing_book_is_never_moved() {
        var a = phone(), id = bid(a, "Pride")
        a.player.loadBook(id); a.player.play()
        compare(a.player.playing, true)
        var at = a.player.positionSec
        a.continuity.listen(id, true, 1.0)
        wait(150)
        compare(a.player.positionSec, at)
        compare(a.player.adoptions, 0)
        compare(a.cross.asked.length, 0)
        // and a conversion that arrives after the user pressed play is dropped
        var b = phone(), id2 = bid(b, "Pride")
        b.reader.convertManually = true
        b.continuity.listen(id2, false, 1.0)
        tryVerify(function () { return b.reader.conversions.length === 1 })
        tryCompare(b.player, "bookId", id2)
        b.player.play()
        b.reader.answerConversion(b.reader.conversions[0].token)
        wait(250)
        compare(b.player.adoptions, 0)
        compare(b.snackbar.shown, false)
    }
    function test_nothing_is_asked_without_an_ebook_or_with_the_switch_off() {
        var a = phone(), other = bid(a, "Dracula")
        a.continuity.listen(other, true, 1.0)
        tryCompare(a.player, "playing", true)
        compare(a.cross.asked.length, 0, "an audiobook without an ebook: no question")
        var b = phone(), id = bid(b, "Pride")
        b.cross.enabled = false
        b.continuity.listen(id, true, 1.0)
        tryCompare(b.player, "playing", true)
        compare(b.cross.asked.length, 0)
        compare(b.player.adoptions, 0)
    }
    function test_a_tile_tap_loads_paused_at_the_reading_position_and_opens_now_playing() {
        var a = phone(), id = bid(a, "Pride")
        a.openBookPlayer(id)
        tryCompare(a.player, "adoptions", 1)
        compare(a.player.bookId, id)
        compare(a.player.playing, false)
        compare(a.player.positionSec, 5000)
        tryCompare(a, "nowPlayingOpen", true)
        compare(a.snackbar.text, "Resumed from where you stopped reading (Chapter 7)")
    }
    function test_a_tile_tap_asks_for_a_parked_load_because_a_plain_load_from_a_ui_plays() {
        // The real core plays a title the moment a UI's loadBook has loaded it (CoreServer::playWhenLoaded). A tile must park it.
        var a = phone(), id = bid(a, "Dracula")
        a.openBookPlayer(id)
        tryCompare(a.player, "bookId", id)
        compare(a.player.parkedLoads, 1)
        compare(a.player.playing, false)
        tryCompare(a, "nowPlayingOpen", true)
    }
    function test_a_tile_tap_on_the_book_that_is_already_loaded_and_paused_follows_the_reading_too() {
        var a = phone(), id = bid(a, "Pride")
        a.player.loadBook(id)
        a.player.seek(300)
        compare(a.player.playing, false)
        a.openBookPlayer(id)
        tryCompare(a.player, "adoptions", 1)
        compare(a.player.positionSec, 5000)
    }

    // ------------------------------------------------------------------ Read (phone)
    function test_read_opens_where_the_audio_stopped_with_undo() {
        var a = phone(), id = bid(a, "Pride")
        a.cross.answer = { winner: "audio", convert: true, margin: 3600000, audioSec: 777, ebookLocation: "", reason: "audio-newer" }
        a.reader.convertAnswer = { ok: true, cfi: "epubcfi(/6/6!/4/2/1:0)", chapter: "Chapter 9" }
        a.continuity.read(id, id, "epub")
        tryVerify(function () { return a.reader.adoptedAt.length === 1 })
        compare(a.reader.conversions[0].toAudio, false)
        compare(a.reader.conversions[0].sec, 777)
        compare(a.reader.openedItems[0], id + ":epub")
        tryCompare(a.snackbar, "shown", true)
        compare(a.snackbar.text, "Opened where you stopped listening")
        compare(a.snackbar.actionText, "Undo")
        a.snackbar.callback()
        compare(a.reader.ownRestores, 1)
        compare(a.cross.declines[0].winner, "audio")
    }
    function test_read_keeps_the_readers_own_place_when_reading_is_newest() {
        var a = phone(), id = bid(a, "Pride")        // the default answer says the ebook is the newest
        a.continuity.read(id, id, "epub")
        wait(250)
        compare(a.reader.openedItems.length, 1)
        compare(a.reader.conversions.length, 0)
        compare(a.reader.adoptedAt.length, 0)
        compare(a.snackbar.shown, false)
    }
    function test_read_never_moves_a_reader_the_user_has_used() {
        var a = phone(), id = bid(a, "Pride")
        a.cross.answer = { winner: "audio", convert: true, margin: 1, audioSec: 777, ebookLocation: "", reason: "audio-newer" }
        a.reader.convertManually = true
        a.continuity.read(id, id, "epub")
        tryVerify(function () { return a.reader.conversions.length === 1 })
        a.reader.nextPage()                          // the user turned a page before the conversion answered
        a.reader.answerConversion(a.reader.conversions[0].token)
        wait(250)
        compare(a.reader.adoptedAt.length, 0)
        compare(a.snackbar.shown, false)
    }
    function test_read_without_a_word_map_opens_as_before() {
        var a = phone(), id = bid(a, "Pride")
        a.cross.answer = { winner: "audio", convert: true, margin: 1, audioSec: 777, ebookLocation: "", reason: "audio-newer" }
        a.reader.convertAnswer = { ok: false, reason: "no-word-map" }
        a.continuity.read(id, id, "epub")
        wait(300)
        compare(a.reader.openedItems.length, 1)
        compare(a.reader.adoptedAt.length, 0)
        compare(a.snackbar.shown, false)
    }
    function test_an_ebook_only_title_is_read_as_before() {
        var a = phone(), id = bid(a, "Emma")
        a.continuity.read(id, id, "epub")
        wait(200)
        compare(a.cross.asked.length, 0)
        compare(a.reader.openedItems[0], id + ":epub")
    }

    // ------------------------------------------------------------------ the setting
    // ------------------------------------------------------------------ Play on a book that is already open (transport buttons)
    function parked(a) {
        var id = bid(a, "Pride")
        a.player.loadBook(id)                       // loaded, paused, at the audio position
        a.player._jump(300)                    // a setup jump, not a user seek (a seek would offer the "Jumped from" Undo)
        compare(a.player.playing, false)
        return id
    }
    function test_play_on_the_open_book_resumes_from_the_reading_position_with_undo() {
        var a = phone(), id = parked(a)
        a.continuity.togglePlay()
        tryCompare(a.player, "adoptions", 1)
        compare(a.player.positionSec, 5000)
        tryCompare(a.player, "playing", true)
        compare(a.reader.conversions.length, 1)
        compare(a.snackbar.text, "Resumed from where you stopped reading (Chapter 7)")
        compare(a.snackbar.actionText, "Undo")
        a.snackbar.callback()
        compare(a.cross.declines[0].winner, "ebook")
        compare(a.cross.declines[0].id, id)
    }
    function test_pause_never_asks_and_a_playing_book_is_never_moved() {
        var a = phone(), id = parked(a)
        a.player.play()
        a.continuity.togglePlay()                    // pause
        compare(a.player.playing, false)
        compare(a.cross.asked.length, 0)
        compare(a.player.adoptions, 0)
        compare(a.player.positionSec, 300)
    }
    function test_play_with_the_audio_newer_or_a_tie_plays_where_it_is() {
        var a = phone(), id = parked(a)
        a.cross.answer = { winner: "none", convert: false, margin: 20000, audioSec: 300, ebookLocation: "", reason: "tie" }   // within 30 s
        a.continuity.togglePlay()
        tryCompare(a.player, "playing", true)
        compare(a.player.positionSec, 300)
        compare(a.player.adoptions, 0)
        compare(a.snackbar.shown, false)
    }
    function test_play_without_a_word_map_or_with_the_switch_off_plays_where_it_is() {
        var a = phone(), id = parked(a)
        a.reader.convertAnswer = { ok: false, reason: "gap" }
        a.continuity.togglePlay()
        tryCompare(a.player, "playing", true)
        compare(a.player.positionSec, 300)
        compare(a.player.adoptions, 0)
        var b = phone(), id2 = parked(b)
        b.cross.enabled = false
        b.continuity.togglePlay()
        tryCompare(b.player, "playing", true)
        compare(b.cross.asked.length, 0)
        compare(b.player.positionSec, 300)
    }
    function test_a_second_press_while_the_position_is_worked_out_is_ignored() {
        var a = phone(), id = parked(a)
        a.reader.convertManually = true
        a.continuity.togglePlay()
        tryVerify(function () { return a.reader.conversions.length === 1 })
        a.continuity.togglePlay()
        a.continuity.togglePlay()
        compare(a.cross.asked.length, 1)
        compare(a.reader.conversions.length, 1)
        compare(a.player.playing, false)
        a.reader.answerConversion(a.reader.conversions[0].token)
        tryCompare(a.player, "playing", true)
        compare(a.player.adoptions, 1)
    }
    function test_a_book_that_started_playing_meanwhile_is_not_moved() {
        var a = phone(), id = parked(a)
        a.reader.convertManually = true
        a.continuity.togglePlay()
        tryVerify(function () { return a.reader.conversions.length === 1 })
        a.player.play()                              // e.g. the headset button
        a.reader.answerConversion(a.reader.conversions[0].token)
        wait(250)
        compare(a.player.adoptions, 0)
        compare(a.player.positionSec, 300)
        compare(a.snackbar.shown, false)
    }
    function test_the_mini_player_and_the_now_playing_buttons_go_through_it() {
        var a = phone(), id = parked(a)
        var mini = find(a.contentItem, function (x) { return x.Accessible && x.Accessible.name === "Play" && x.visible && x.width > 0 })
        verify(mini, "a visible Play button")
        mouseClick(mini)
        tryCompare(a.player, "adoptions", 1)
        tryCompare(a.player, "playing", true)
        a.player.pause()
        // the full-screen player's big button
        var b = phone(), id2 = parked(b)
        b.openNowPlaying()
        tryCompare(b, "nowPlayingOpen", true)
        waitForRendering(b.contentItem, 2000)
        var big = byName(b.nowPlayingSheet, "play")
        verify(big, "Now Playing play button")
        mouseClick(big)
        tryCompare(b.player, "adoptions", 1)
        tryCompare(b.player, "playing", true)
        compare(b.player.positionSec, 5000)
    }
    function test_the_read_tile_leaves_now_playing_so_the_reader_is_not_hidden_behind_it() {
        // the reader is drawn below the sheets: with Now Playing left open the reader opened out of sight
        var a = phone(), id = parked(a)
        a.openNowPlaying()
        tryCompare(a, "nowPlayingOpen", true)
        waitForRendering(a.contentItem, 2000)
        var tile = byName(a.nowPlayingSheet, "readTile")
        verify(tile, "Read tile")
        mouseClick(tile)
        tryCompare(a, "readerOpen", true)
        tryCompare(a, "nowPlayingOpen", false)
    }
    function test_playBook_for_media_buttons_follows_the_reading_too() {
        var a = phone(), id = bid(a, "Pride")
        a.playBook(id)
        tryCompare(a.player, "adoptions", 1)
        tryCompare(a.player, "playing", true)
        compare(a.player.positionSec, 5000)
        // a book that is playing is left alone
        a.playBook(id)
        wait(150)
        compare(a.player.adoptions, 1)
    }
    function test_desktop_transport_play_button_goes_through_it() {
        var a = desktop(), id = bid(a, "Pride")
        a.player.loadBook(id)
        a.player.seek(300)
        tryVerify(function () { return byName(a.contentItem, "play") !== null })
        mouseClick(byName(a.contentItem, "play"))
        tryCompare(a.player, "adoptions", 1)
        tryCompare(a.player, "playing", true)
        compare(a.player.positionSec, 5000)
        tryCompare(a.undoNotice, "visible", true)
        compare(a.undoNotice.text, "Resumed from where you stopped reading (Chapter 7)")
    }

    function test_phone_settings_switch() {
        var a = phone()
        a.selectTab(3)
        waitForRendering(a.contentItem, 3000)
        var st = a.currentStack.currentItem
        var sw = find(st, function (x) { return x.objectName === "continueSwitch" })
        verify(sw, "the row")
        compare(sw.on, true, "on by default")
        compare(sw.label, "Continue between listening and reading")
        st.flick.contentY = Math.max(0, sw.mapToItem(st.flick.contentItem, 0, 0).y - 200)
        waitForRendering(a.contentItem, 3000)
        mouseClick(sw)
        compare(a.cross.enabled, false)
        compare(sw.on, false)
        mouseClick(sw)
        compare(a.cross.enabled, true)
    }

    // ------------------------------------------------------------------ the desktop window
    function test_desktop_listen_and_read_notice_with_undo() {
        var a = desktop(), id = bid(a, "Pride")
        a.openBook(id)
        tryCompare(a.player, "adoptions", 1)
        compare(a.player.playing, false)
        compare(a.player.positionSec, 5000)
        tryCompare(a.undoNotice, "visible", true)
        compare(a.undoNotice.text, "Resumed from where you stopped reading (Chapter 7)")
        a.undoNotice.callback()
        compare(a.cross.declines[0].winner, "ebook")

        a.cross.answer = { winner: "audio", convert: true, margin: 1, audioSec: 777, ebookLocation: "", reason: "audio-newer" }
        a.undoNotice.dismiss()
        a.readBook(id, "epub")
        tryVerify(function () { return a.reader.adoptedAt.length === 1 })
        tryCompare(a.undoNotice, "visible", true)
        compare(a.undoNotice.text, "Opened where you stopped listening")
        compare(a.page, "reader")
    }
    function test_desktop_settings_checkbox() {
        var a = desktop()
        a.navigate("settings")
        waitForRendering(a.contentItem, 3000)
        var cb = find(a.contentItem, function (x) { return x.objectName === "continueSwitch" })
        verify(cb, "the checkbox")
        compare(cb.checked, true)
        cb.toggle(); cb.toggled()                // what a click does
        compare(a.cross.enabled, false)
    }
}
