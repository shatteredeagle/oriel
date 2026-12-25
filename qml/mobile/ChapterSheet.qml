// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Chapters and Bookmarks as two tabs (design 4.5). A tap seeks; the current chapter is
// highlighted and scrolled into view. `embedded` is the tablet two-column layout, where the
// same tabs sit in the right column of Now Playing instead of a bottom sheet.
Item {
    id: root
    property QtObject player
    property var win: null
    property bool embedded: false
    property int tab: 0                  // 0 Chapters, 1 Bookmarks
    // open on Bookmarks with the bookmark nearest to this time in rename mode (-1: none)
    property real renameNear: -1
    signal closeRequested()

    readonly property alias chapterList: chapters
    readonly property alias bookmarkList: bookmarks

    // bookmark row nearest to a position, -1 for none
    function nearestBookmark(sec) {
        var best = -1, bd = 1e12
        for (var i = 0; i < player.bookmarks.count; ++i) {
            var d = Math.abs(player.bookmarks.get(i).timeSec - sec)
            if (d < bd) { bd = d; best = i }
        }
        return best
    }
    function renameNearest(sec) { tab = 1; bookmarks.startEdit(nearestBookmark(sec)) }
    Component.onCompleted: if (renameNear >= 0) Qt.callLater(function () { root.renameNearest(root.renameNear) })

    implicitWidth: 360
    implicitHeight: root.embedded ? 400 : 560
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Chapters and bookmarks")

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.embedded ? 0 : 8
        spacing: 8
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 8
            spacing: 8
            NpChip {
                Layout.fillWidth: true
                text: qsTr("Chapters")
                checkable: true; checked: root.tab === 0
                Accessible.name: qsTr("Chapters tab")
                onClicked: root.tab = 0
            }
            NpChip {
                Layout.fillWidth: true
                text: qsTr("Bookmarks")
                checkable: true; checked: root.tab === 1
                Accessible.name: qsTr("Bookmarks tab")
                onClicked: root.tab = 1
            }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.tab
            ChapterList { id: chapters; objectName: "chapterList"; player: root.player; touch: true }
            BookmarkList { id: bookmarks; player: root.player; touch: true
                          notify: root.win && typeof root.win.showSnackbar === "function" ? function (t, a, cb) { root.win.showSnackbar(t, a, cb) } : null }
        }
    }
}
