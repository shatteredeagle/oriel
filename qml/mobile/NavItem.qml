// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// One destination of the TabBar or the NavRail: glyph over a label, 48 dp minimum, never colour alone
// (the current one is also bold and sits on a pill).
AbstractButton {
    id: root
    property string glyph
    property bool current: false
    property string badge: ""                 // short text, e.g. a count of active downloads
    property bool railStyle: false
    Accessible.role: Accessible.PageTab
    Accessible.name: badge.length ? qsTr("%1, %2").arg(text).arg(badge) : text
    Accessible.selected: current
    Accessible.focusable: true
    Accessible.onPressAction: clicked()
    implicitWidth: Theme.touchMin * 1.5
    implicitHeight: railStyle ? 64 : Theme.tabBarHeight
    focusPolicy: Qt.StrongFocus

    background: Rectangle {
        color: root.down ? Theme.hover : "transparent"
        Rectangle { visible: root.visualFocus; anchors.fill: parent; anchors.margins: 2; color: "transparent"; border.width: 2; border.color: Theme.highlight; radius: 6 }
    }
    contentItem: Column {
        spacing: 2
        Item {
            width: parent.width; height: 30
            // current marker: a pill behind the glyph, so it is not only the colour that changes
            Rectangle {
                visible: root.current
                anchors.centerIn: parent
                width: 56; height: 30; radius: 15
                color: Qt.alpha(Theme.highlight, 0.18)
            }
            Glyph {
                anchors.centerIn: parent
                width: 24; height: 24
                name: root.glyph
                color: root.current ? Theme.highlight : Theme.secondaryText
                stroke: root.current ? 2.2 : 1.8
            }
            Rectangle {
                visible: root.badge.length > 0
                x: parent.width / 2 + 6; y: 0
                width: Math.max(16, badgeLabel.implicitWidth + 8); height: 16; radius: 8
                color: Theme.highlight
                Label { textFormat: Text.PlainText; id: badgeLabel; anchors.centerIn: parent; text: root.badge; font.pointSize: Theme.smallPt * 0.85; color: Theme.highlightedText; Accessible.ignored: true }
            }
        }
        Label {
            textFormat: Text.PlainText
            width: parent.width
            text: root.text
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            // bars cap their label scale at 1.3 (Material does the same): four labels must fit one line
            font.pointSize: Theme.smallPt * 0.92 * Math.min(1, 1.3 / Theme.fontScale)
            font.weight: root.current ? Font.DemiBold : Font.Normal
            color: root.current ? Theme.text : Theme.secondaryText
            Accessible.ignored: true
        }
    }
}
