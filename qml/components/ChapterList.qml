// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// The chapters of the loaded book: the current one highlighted and kept in view, a tap seeks.
// Used by the desktop Now Playing view and the phone chapter sheet (`touch`: 48 dp rows,
// pressed feedback instead of hover).
ListView {
    id: cl
    property QtObject player
    property bool touch: Theme.isMobile === true
    clip: true
    model: player.chapters
    currentIndex: player.chapterIndex
    keyNavigationEnabled: true
    activeFocusOnTab: true
    ScrollBar.vertical: ScrollBar {}
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Chapters")
    function center() { forceLayout(); positionViewAtIndex(Math.max(0, currentIndex), ListView.Center); if (!userMoved) settle.restart() }
    // a view that is still sizing itself centres on estimated row positions; once more, after
    // the rows have been laid out
    Timer { id: settle; interval: 120; onTriggered: if (!cl.userMoved && !cl.dragging) { cl.forceLayout(); cl.positionViewAtIndex(Math.max(0, cl.currentIndex), ListView.Center) } }
    Component.onCompleted: Qt.callLater(center)
    onHeightChanged: if (!moving && !dragging) Qt.callLater(center)
    // rows can arrive after the first layout (a sheet that is still sizing itself): keep the
    // current chapter centred until the user scrolls
    property bool userMoved: false
    onDraggingChanged: if (dragging) userMoved = true
    onVisibleChanged: if (visible) Qt.callLater(center)
    Connections {
        target: cl.player
        function onChapterIndexChanged() {
            if (!cl.moving && !cl.dragging) cl.positionViewAtIndex(cl.currentIndex, ListView.Contain)
        }
    }
    Keys.onReturnPressed: player.seekToChapter(currentIndex)
    delegate: ItemDelegate {
        id: ch
        required property int index
        required property string title
        required property double startSec
        required property double endSec
        readonly property bool isCurrent: index === cl.player.chapterIndex
        readonly property bool played: index < cl.player.chapterIndex
        width: cl.width
        height: cl.touch ? 48 : 34
        hoverEnabled: !cl.touch
        leftPadding: 12; rightPadding: 12
        topPadding: 0; bottomPadding: 0
        Accessible.name: qsTr("Chapter %1, %2, %3").arg(index + 1).arg(title).arg(Fmt.duration(endSec - startSec))
        Accessible.selected: isCurrent
        onClicked: cl.player.seekToChapter(index)
        background: Rectangle {
            radius: 5
            color: ch.isCurrent ? Theme.highlight : ((ch.hovered || (cl.touch && ch.down)) ? Theme.hover : "transparent")
            // the keyboard cursor (Up/Down move it, Return seeks to it): drawn while the list has focus (R3U-18c)
            readonly property bool cursor: ch.ListView.isCurrentItem && cl.activeFocus && !cl.touch
            border.width: cursor ? 2 : 0
            border.color: ch.isCurrent ? Theme.highlightedText : Theme.highlight
        }
        contentItem: RowLayout {
            spacing: 10
            readonly property color fg: ch.isCurrent ? Theme.highlightedText : (ch.played ? Theme.secondaryText : Theme.text)
            readonly property color fg2: ch.isCurrent ? Qt.alpha(Theme.highlightedText, 0.85) : Theme.secondaryText
            Label {
                textFormat: Text.PlainText
                Layout.preferredWidth: 28
                text: ch.index + 1
                horizontalAlignment: Text.AlignRight
                color: parent.fg2
                font.features: { "tnum": 1 }
            }
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: ch.title; elide: Text.ElideRight; color: parent.fg; font.bold: ch.isCurrent }
            Label {
                textFormat: Text.PlainText
                text: Fmt.duration(ch.endSec - ch.startSec)
                color: parent.fg2
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
        }
    }
}
