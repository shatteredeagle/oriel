// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// Small cover + title / author / chapter. Clicking opens Now Playing.
Item {
    id: root
    property QtObject player
    property int coverSize: 52
    signal activated()
    implicitHeight: coverSize
    implicitWidth: 240
    activeFocusOnTab: true
    readonly property bool takesSpace: true      // Space presses this element (activated), not play/pause (AppWindow.spaceFree)
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("Now playing: %1 by %2. Open Now Playing.").arg(Fmt.cleanTitle(player.title)).arg(player.author)
    Keys.onReturnPressed: activated()
    Keys.onSpacePressed: activated()
    Accessible.onPressAction: activated()

    RowLayout {
        anchors.fill: parent
        spacing: 12
        CoverImage {
            Layout.preferredWidth: root.coverSize
            Layout.preferredHeight: root.coverSize
            title: root.player.title
            author: root.player.author
            source: root.player.coverUrl
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 1
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: Fmt.cleanTitle(root.player.title)
                font.bold: true
                elide: Text.ElideRight
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.player.chapterTitle
                color: Theme.text
                elide: Text.ElideRight
                font.pointSize: Theme.smallPt
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: Fmt.authors(root.player.author).join(", ")
                color: Theme.secondaryText
                elide: Text.ElideRight
                font.pointSize: Theme.smallPt
            }
        }
    }
    MouseArea { anchors.fill: parent; onClicked: root.activated() }
    // focus ring
    Rectangle {
        anchors.fill: parent; anchors.margins: -2
        radius: 4; color: "transparent"
        border.width: root.activeFocus ? 2 : 0
        border.color: Theme.highlight
    }
}
