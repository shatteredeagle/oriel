// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

TextField {
    id: field
    placeholderText: qsTr("Search")
    leftPadding: 30
    rightPadding: clearBtn.visible ? 28 : 8
    selectByMouse: true
    Accessible.name: qsTr("Search library")
    Accessible.role: Accessible.EditableText
    Keys.onEscapePressed: { text = ""; focus = false }

    Glyph {
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        width: 15; height: 15
        name: "search"
        stroke: 2
        color: Theme.secondaryText
    }
    MouseArea {
        id: clearBtn
        visible: field.text.length > 0
        width: 22; height: 22
        anchors.right: parent.right
        anchors.rightMargin: 3
        anchors.verticalCenter: parent.verticalCenter
        cursorShape: Qt.ArrowCursor
        onClicked: field.text = ""
        Accessible.name: qsTr("Clear search")
        Accessible.role: Accessible.Button
        Accessible.onPressAction: field.text = ""
        Glyph { anchors.centerIn: parent; width: 11; height: 11; name: "close"; stroke: 2.4; color: Theme.secondaryText }
    }
}
