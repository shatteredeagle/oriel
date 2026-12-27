// SPDX-License-Identifier: MIT
import QtQuick
import ".."

// Entry point for mock mode: the real AppWindow wired to the stand-ins.
// The C++ app replaces this file with a Main.qml that passes the real
// abp::LibraryModel / PlayerController / Session instead.
AppWindow {
    id: win
    library: MockLibrary { id: lib; libraryId: win.session.currentLibraryId }
    session: MockSession {}
    downloads: MockDownloads { id: dl; library: lib }
    reader: MockReader {}
    cross: MockCross {}
    sync: MockSync {}
    updater: MockUpdates {}
    // Back to the demo state: used at start-up and by the render harness between scenes.
    function resetDemo() {
        closeMenus()
        player.setMuted(false); player.setVolume(1)
        session.multiLibrary = false
        session.currentLibraryId = "books"
        clearFilter()
        setSort(0, false)
        var pl = player
        dl.seed([pl.ids("Dracula"), pl.ids("Frankenstein"), pl.ids("Pride and Prejudice"), pl.ids("The Time Machine"), pl.ids("Alice")])
    }
    function emptyDownloads() { dl.removeAll() }
    player: MockPlayer {
        library: lib
        // start with a half-read book loaded, paused
        Component.onCompleted: {
            loadBook(initialBook()); seek(durationSec * 0.38)
            // a few bookmarks and downloads so the first screens look lived in
            addBookmarkAt(durationSec * 0.11, qsTr("Call me Ishmael"))
            addBookmarkAt(durationSec * 0.23, qsTr("%1, 12:40").arg(chapters.get(Math.min(5, chapters.count - 1)).title))
            addBookmarkAt(durationSec * 0.31, qsTr("Re-listen: the white whale"))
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
