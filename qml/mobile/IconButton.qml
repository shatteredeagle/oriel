// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// Round 48 dp icon button for the phone pages: a Glyph centred in a full-size hit area. `tip` is the accessible name
// (there is no hover on a phone, so no tooltip). Pressed feedback uses Theme.hover.
AbstractButton {
    id: root
    property string glyph
    property string tip
    property string badge: "30"
    property real glyphSize: 24
    property color color: Theme.text
    implicitWidth: Theme.touchMin
    implicitHeight: Theme.touchMin
    focusPolicy: Qt.StrongFocus
    Accessible.name: tip
    Accessible.role: Accessible.Button
    contentItem: Item {
        Glyph {
            anchors.centerIn: parent
            width: root.glyphSize; height: root.glyphSize
            name: root.glyph; badge: root.badge
            color: root.color
            opacity: root.enabled ? 1 : 0.4
        }
    }
    background: Rectangle {
        radius: width / 2
        color: root.down ? Theme.hover : "transparent"
        border.width: root.visualFocus ? 2 : 0
        border.color: Theme.highlight
    }
}
