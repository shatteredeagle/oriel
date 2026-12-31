// SPDX-License-Identifier: MIT
import QtQuick
import "../mobile"

// Entry point for mock mode on the phone shell: the real MobileWindow wired to the stand-ins (MockMain.qml is the
// desktop twin). Run on a desktop with:  qml qml/mock/MockMobileMain.qml   (or ORIEL_UI=mobile oriel for the real app).
MobileWindow {
    id: win
    library: MockLibrary { id: lib; libraryId: win.session.currentLibraryId }
    session: MockSession {}
    downloads: MockDownloads { id: dl; library: lib }
    reader: MockReader {}
    cross: MockCross {}
    sync: MockSync {}
    cast: MockCast {}
    platform: MockPlatform {}
    appInfo: MockAppInfo {}
    updater: MockUpdates {}
    // Back to the demo state: used at start-up and by the render harness between scenes.
    function resetDemo() {
        resetNavigation()
        if (reader) { reader.clearSelection(); reader.audioInGap = false; reader.ebookOnly = false; reader.available = false; reader.theme = "auto"
                      reader.following = true; reader.page = 0; reader.chapterSpine = 1; reader.isOpen = false; reader.fontSize = 13 }
        player.setMuted(false); player.setVolume(1)
        session.multiLibrary = false
        dl.waitingForWifi = false
        session.loggedIn = true; session.error = ""
        session.currentLibraryId = "books"
        dl.seed([player.ids("Dracula"), player.ids("Frankenstein"), player.ids("Pride and Prejudice"), player.ids("The Time Machine"), player.ids("Alice")])
    }
    function emptyDownloads() { dl.removeAll() }
    // helpers for the render harness (scenes call them by name)
    function scrollPage(y) { var p = currentStack.currentItem; if (p && p.flick) p.flick.contentY = y }
    function demoChoice() { openSheet(choiceC, { title: qsTr("Skip back"), options: [{ text: qsTr("10 seconds"), value: 10 }, { text: qsTr("15 seconds"), value: 15 }, { text: qsTr("30 seconds"), value: 30 }, { text: qsTr("45 seconds"), value: 45 }, { text: qsTr("60 seconds"), value: 60 }], current: 15 }) }
    function demoConfirm() { openSheet(confirmC, { title: qsTr("Remove all downloads?"), message: qsTr("The books stay in your library and on the server. You can download them again later."), confirmText: qsTr("Remove All") }) }
    // continue between listening and reading: a merged title (Pride and Prejudice) whose ebook was read last / whose audio was played last
    function demoContinue(readSide) {
        var id = player.ids("Pride")
        library.withEbookIds = [id]
        reader.saveServer("http://bridge.local", "me", "pw")
        reader.available = true
        if (readSide) {
            cross.answer = { winner: "audio", convert: true, margin: 3600000, audioSec: 20000, ebookLocation: "", reason: "audio-newer" }
            reader.convertAnswer = { ok: true, cfi: "epubcfi(/6/6!/4/2/1:0)", chapter: "Chapter 12" }
            continuity.read(id, id, "epub")
            openReader(false)
        } else {
            cross.answer = { winner: "ebook", convert: true, margin: 3600000, audioSec: 100, ebookLocation: "epubcfi(/6/10!/4/2/1:5)", reason: "ebook-newer" }
            reader.convertAnswer = { ok: true, sec: 21400, cfi: "", chapter: "Chapter 12" }
            openBookPlayer(id)
        }
    }
    function demoSnackbar() { showSnackbar(qsTr("Removed Dracula"), qsTr("Undo"), function () {}) }
    function swipeFirstRow() { var p = currentStack.currentItem; if (p && p.list && p.list.itemAtIndex(0)) p.list.itemAtIndex(0).swipe.position = -0.4 }
    Component { id: choiceC; ChoiceSheet {} }
    Component { id: confirmC; ConfirmSheet {} }
    player: MockPlayer {
        library: lib
        Component.onCompleted: {
            loadBook(initialBook()); seek(durationSec * 0.38)
            addBookmarkAt(durationSec * 0.11, qsTr("Call me Ishmael"))
            addBookmarkAt(durationSec * 0.23, qsTr("%1, 12:40").arg(chapters.get(Math.min(5, chapters.count - 1)).title))
            win.resetDemo()
        }
        function ids(prefix) {
            for (var i = 0; i < lib.count; ++i)
                if (lib.get(i).title.indexOf(prefix) === 0) return lib.get(i).bookId
            return lib.get(0).bookId
        }
        function initialBook() { return ids("Moby Dick") }
    }
}
