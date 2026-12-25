// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "Fmt.js" as Fmt

// Compact chapter picker opened from the transport bar.
Popup {
    id: pop
    property QtObject player
    padding: 4
    width: 340
    height: Math.min(380, list.contentHeight + 8)
    modal: false
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
    focus: true
    onOpened: { list.positionViewAtIndex(Math.max(0, player.chapterIndex), ListView.Center); list.forceActiveFocus() }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        model: pop.player ? pop.player.chapters : null
        currentIndex: pop.player ? pop.player.chapterIndex : -1
        keyNavigationEnabled: true
        focus: true
        function pick() { if (currentIndex >= 0) { pop.player.seekToChapter(currentIndex); pop.close() } }
        Keys.onReturnPressed: pick()
        Keys.onEnterPressed: pick()
        ScrollBar.vertical: ScrollBar {}
        Accessible.name: qsTr("Chapters")
        delegate: ItemDelegate {
            required property int index
            required property string title
            required property double startSec
            width: ListView.view.width
            height: 28
            highlighted: ListView.isCurrentItem && list.activeFocus || index === pop.player.chapterIndex
            Accessible.name: title
            onClicked: { pop.player.seekToChapter(index); pop.close() }
            contentItem: Row {
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    width: 26; text: index + 1
                    horizontalAlignment: Text.AlignRight
                    color: highlighted ? palette.highlightedText : Theme.secondaryText
                    font.features: { "tnum": 1 }
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    textFormat: Text.PlainText
                    width: parent.width - 26 - 56 - 16
                    text: title; elide: Text.ElideRight
                    color: highlighted ? palette.highlightedText : palette.text
                    anchors.verticalCenter: parent.verticalCenter
                }
                Label {
                    textFormat: Text.PlainText
                    width: 56; text: Fmt.clock(startSec)
                    horizontalAlignment: Text.AlignRight
                    color: highlighted ? palette.highlightedText : Theme.secondaryText
                    font.features: { "tnum": 1 }
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            background: Rectangle {
                radius: 4
                color: highlighted ? palette.highlight : (hovered ? Theme.hover : "transparent")
            }
        }
    }
}
