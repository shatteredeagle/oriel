// SPDX-License-Identifier: MIT
import QtQuick
import "../../qml/mock"
import "../../qml/mobile"
import "../../qml/components"

// Now Playing sheet on mock data, no shell. Shared by the tests (tst_mobile_nowplaying.qml) and
// the renderer (render/mobile_main.cpp). Without M1's MobileWindow the sheet uses its own
// fallback sub-sheet host and snackbar.
Item {
    id: scene
    width: 360; height: 800
    property alias player: player
    property alias sheet: np
    property alias prefs: prefs
    property alias reader: reader
    property alias cast: cast
    property alias library: lib
    property int closed: 0
    property var shell: null          // optional stand-in for MobileWindow

    // the loaded title has an ebook: the Read tile shows
    Connections { target: player; function onBookIdChanged() { Qt.callLater(function () { lib.withEbookIds = [player.bookId] }) } }
    Prefs { id: prefs }
    MockLibrary { id: lib; libraryId: "books" }
    MockReader { id: reader }
    MockCast { id: cast }
    MockPlayer {
        id: player
        library: lib
        Component.onCompleted: {
            loadBook(ids("Moby Dick")); seek(durationSec * 0.38)
            addBookmarkAt(durationSec * 0.11, qsTr("Call me Ishmael"))
            addBookmarkAt(durationSec * 0.23, qsTr("Chapter 6, 12:40"))
            addBookmarkAt(durationSec * 0.31, qsTr("Re-listen: the white whale"))
        }
        function ids(prefix) {
            for (var i = 0; i < lib.count; ++i) if (lib.get(i).title.indexOf(prefix) === 0) return lib.get(i).bookId
            return lib.get(0).bookId
        }
    }
    NowPlayingSheet {
        id: np
        anchors.fill: parent
        player: player
        library: lib
        prefs: prefs
        reader: reader
        cast: cast
        win: scene.shell
        onCloseRequested: scene.closed++
    }
    // render harness entry: open a sub sheet by name
    function show(name) {
        if (name === "speed") np.openSub(Qt.createComponent("../../qml/mobile/SpeedSheet.qml"), { player: player, prefs: prefs })
        else if (name === "sleep") np.openSub(Qt.createComponent("../../qml/mobile/SleepSheet.qml"), { player: player, prefs: prefs })
        else if (name === "sleep-active") { player.startSleep(30); np.openSub(Qt.createComponent("../../qml/mobile/SleepSheet.qml"), { player: player, prefs: prefs, endOfChapter: false }) }
        else if (name === "chapters") np.openChapters(0)
        else if (name === "bookmarks") np.openChapters(1)
        else if (name === "snackbar") np.addBookmark()
        else if (name === "scrub") { np.dragY = 0 }
    }
    function reset() { player.cancelSleep(); player.setRate(1); player.seek(player.durationSec * 0.38); reader.available = true; np.closeSub() }
}
