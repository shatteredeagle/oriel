// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

ItemDelegate {
    id: row
    property string key
    property string label
    property int count: -1
    property bool selected: false
    height: 30
    leftPadding: 8; rightPadding: 8
    property bool showFocus: false
    highlighted: selected
    focusPolicy: Qt.NoFocus          // the list owns keyboard focus
    Accessible.name: count >= 0 ? (count === 1 ? qsTr("%1, 1 book").arg(label) : qsTr("%1, %2 books").arg(label).arg(count)) : label
    Accessible.role: Accessible.ListItem
    Accessible.selected: selected

    contentItem: Row {
        spacing: 6
        Label {
            textFormat: Text.PlainText
            width: parent.width - countLabel.width - (countLabel.visible ? 6 : 0)
            anchors.verticalCenter: parent.verticalCenter
            text: row.label
            elide: Text.ElideRight
            color: row.selected ? Theme.highlightedText : Theme.text
        }
        Label {
            textFormat: Text.PlainText
            id: countLabel
            visible: row.count >= 0
            anchors.verticalCenter: parent.verticalCenter
            text: row.count
            font.pointSize: Theme.smallPt
            font.features: { "tnum": 1 }
            color: row.selected ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
        }
    }
    background: Rectangle {
        radius: 5
        color: row.selected ? Theme.highlight : (row.hovered ? Theme.hover : "transparent")
        border.width: row.showFocus ? 2 : 0
        border.color: Theme.highlightedText
    }
}
