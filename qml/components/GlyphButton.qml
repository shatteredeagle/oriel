// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

// Flat tool button with a drawn glyph; the tooltip doubles as accessible name.
// `touch` (default: on the phone shell) gives a 48 x 48 hit area, a pressed disc instead
// of hover feedback and no tooltip; the desktop look is unchanged.
ToolButton {
    id: control
    property string glyph
    property string tip
    property string badge: "30"
    property real glyphSize: 20
    property bool touch: Theme.isMobile === true
    implicitWidth: touch ? Math.max(48, glyphSize + 16) : 36
    implicitHeight: touch ? Math.max(48, glyphSize + 16) : 36
    flat: true
    hoverEnabled: !touch
    focusPolicy: Qt.StrongFocus
    Accessible.name: tip
    Accessible.role: Accessible.Button
    // The tip can hold a book title from the server: plain text, never rich text.
    ToolTip.toolTip.contentItem: Label { text: control.ToolTip.text; textFormat: Text.PlainText; font: control.ToolTip.toolTip.font; color: control.ToolTip.toolTip.palette.toolTipText }
    ToolTip.visible: hovered && tip.length > 0 && !touch
    ToolTip.delay: 600
    ToolTip.text: tip
    // Touch: never show the style's own button plate (Basic draws a grey square for down/focus/hover states; native Android
    // styles draw more). Only our round pressed disc below is visible, so the look is style-independent.
    Binding { target: control.background; property: "visible"; value: false; when: control.touch && control.background !== null }
    // pressed feedback for fingers
    Rectangle {
        z: -1
        visible: control.touch && control.down
        anchors.centerIn: parent
        width: Math.min(parent.width, parent.height); height: width
        radius: width / 2
        color: Qt.alpha(control.palette.buttonText, 0.14)
    }
    contentItem: Glyph {
        name: control.glyph
        badge: control.badge
        color: control.checked ? control.palette.highlight : control.palette.buttonText
        opacity: control.enabled ? 1 : 0.4
        implicitWidth: control.glyphSize
        implicitHeight: control.glyphSize
    }
}
