// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// Three dots in a 48 x 48 hit area: the visible alternative to a long press.
AbstractButton {
    id: btn
    property string tip: qsTr("More actions")
    implicitWidth: 48
    implicitHeight: 48
    focusPolicy: Qt.StrongFocus
    Accessible.name: tip
    Accessible.role: Accessible.Button
    contentItem: Item {
        Column {
            anchors.centerIn: parent
            spacing: 4
            Repeater {
                model: 3
                Rectangle { width: 4; height: 4; radius: 2; color: Theme.secondaryText }
            }
        }
    }
    background: Rectangle {
        radius: width / 2
        color: btn.pressed ? Theme.hover : "transparent"
    }
}
