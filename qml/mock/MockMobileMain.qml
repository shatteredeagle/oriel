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
    // Back to the demo state: used at start-up and by the render harness between scenes.
    function resetDemo() {
        resetNavigation()
        player.setMuted(false); player.setVolume(1)
        session.multiLibrary = false
        session.currentLibraryId = "books"
        dl.seed([player.ids("Dracula"), player.ids("Frankenstein"), player.ids("Pride and Prejudice"), player.ids("The Time Machine"), player.ids("Alice")])
    }
    function emptyDownloads() { dl.removeAll() }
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
