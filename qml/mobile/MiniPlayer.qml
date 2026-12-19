// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// MiniPlayer, 64 dp, only with a book loaded: cover, title, chapter, play/pause, skip forward.
// Tap, or swipe up, opens Now Playing (a thin progress line along the top edge is display only).
Rectangle {
    id: root
    property QtObject player
    property int skipForward: 30
    signal openRequested()
    color: Theme.surface
    implicitHeight: Theme.miniPlayerHeight
    visible: player !== null && player.hasBook
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Now playing: %1, %2. Open player").arg(Fmt.cleanTitle(player ? player.title : "")).arg(player ? player.chapterTitle : "")
    Accessible.onPressAction: root.openRequested()

    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.separator }
    ThinProgress {
        anchors.top: parent.top
        width: parent.width
        thickness: 2
        value: root.player && root.player.durationSec > 0 ? root.player.positionSec / root.player.durationSec : 0
        Accessible.ignored: true
    }
    // whole bar opens Now Playing; the two buttons sit above it and take their own taps
    TapHandler { onTapped: root.openRequested() }
    DragHandler {
        target: null
        xAxis.enabled: false
        onActiveChanged: if (!active && translation.y < -32) root.openRequested()
    }
    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: Theme.gutter
        anchors.rightMargin: 4
        spacing: 12
        CoverImage {
            Layout.preferredWidth: 48; Layout.preferredHeight: 48
            title: root.player ? root.player.title : ""
            author: root.player ? root.player.author : ""
            source: root.player ? root.player.coverUrl : ""
            radius: 4
            Accessible.ignored: true
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Label {
                Layout.fillWidth: true
                text: root.player ? Fmt.cleanTitle(root.player.title) : ""
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                color: Theme.text
                Accessible.ignored: true
            }
            Label {
                Layout.fillWidth: true
                text: root.player ? root.player.chapterTitle : ""
                font.pointSize: Theme.smallPt
                elide: Text.ElideRight
                color: Theme.secondaryText
                Accessible.ignored: true
            }
        }
        AbstractButton {
            id: playBtn
            Layout.preferredWidth: Theme.touchMin; Layout.preferredHeight: Theme.touchMin
            Accessible.name: root.player && root.player.playing ? qsTr("Pause") : qsTr("Play")
            Accessible.role: Accessible.Button
            onClicked: root.player.togglePlay()
            contentItem: Glyph { name: root.player && root.player.playing ? "pause" : "play"; color: Theme.text; implicitWidth: 28; implicitHeight: 28 }
            background: Rectangle { radius: width / 2; color: playBtn.down ? Theme.hover : "transparent" }
        }
        AbstractButton {
            id: fwdBtn
            Layout.preferredWidth: Theme.touchMin; Layout.preferredHeight: Theme.touchMin
            Accessible.name: qsTr("Skip forward %1 seconds").arg(root.skipForward)
            Accessible.role: Accessible.Button
            onClicked: root.player.skip(root.skipForward)
            contentItem: Glyph { name: "fwd"; badge: String(root.skipForward); color: Theme.text; implicitWidth: 28; implicitHeight: 28 }
            background: Rectangle { radius: width / 2; color: fwdBtn.down ? Theme.hover : "transparent" }
        }
    }
}
