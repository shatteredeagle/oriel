// SPDX-License-Identifier: MIT
import QtQuick

// 0..1 progress line. Deliberately thinner than the style's ProgressBar,
// which is too heavy to sit on every cover and row.
Item {
    id: root
    property real value: 0
    property real thickness: 3
    implicitHeight: thickness
    implicitWidth: 80
    Accessible.role: Accessible.ProgressBar
    Accessible.name: qsTr("%1 percent listened").arg(Math.round(value * 100))
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: Theme.separator
    }
    Rectangle {
        width: parent.width * Math.max(0, Math.min(1, root.value))
        height: parent.height
        radius: height / 2
        color: Theme.highlight
    }
}
