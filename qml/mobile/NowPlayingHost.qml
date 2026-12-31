// SPDX-License-Identifier: MIT
import QtQuick
import "../components"

// The full-screen Now Playing sheet as MobileWindow hosts it: a BottomSheet around NowPlayingSheet (the sheet itself is
// a plain content item so it also runs standalone in tests and renders).
BottomSheet {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    fullScreen: true

    // where the action tiles start, in the coordinates of `item` (the shell keeps its notices above them), or -1
    function actionsTopIn(item) { return sheetContent.actionsTopIn(item) }

    NowPlayingSheet {
        id: sheetContent
        anchors.fill: parent
        library: root.library
        player: root.player
        session: root.session
        downloads: root.downloads
        reader: root.reader
        cast: root.win && root.win.cast ? root.win.cast : null
        prefs: root.win && root.win.prefs ? root.win.prefs : null
        win: root.win
        onCloseRequested: root.close()
        // the reader is drawn below the sheets: leave Now Playing, or the reader opens out of sight behind it
        onReadAlongRequested: { if (root.win && typeof root.win.openReader === "function") { root.win.openReader(true); root.close() } }
    }
}
