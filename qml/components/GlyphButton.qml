// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

// Flat tool button with a drawn glyph; the tooltip doubles as accessible name.
ToolButton {
    id: control
    property string glyph
    property string tip
    property string badge: "30"
    property real glyphSize: 20
    implicitWidth: 36
    implicitHeight: 36
    flat: true
    hoverEnabled: true
    focusPolicy: Qt.StrongFocus
    Accessible.name: tip
    Accessible.role: Accessible.Button
    ToolTip.visible: hovered && tip.length > 0
    ToolTip.delay: 600
    ToolTip.text: tip
    contentItem: Glyph {
        name: control.glyph
        badge: control.badge
        color: control.checked ? control.palette.highlight : control.palette.buttonText
        opacity: control.enabled ? 1 : 0.4
        implicitWidth: control.glyphSize
        implicitHeight: control.glyphSize
    }
}
