// SPDX-License-Identifier: MIT
import QtQuick
import "../components"
import QtQuick.Controls

// A 48 dp choice chip for the Now Playing sheets (speed presets, sleep choices, tabs).
// Pressed feedback, no hover. The accessible name defaults to the text.
AbstractButton {
    id: chip
    implicitWidth: Math.max(64, contentItem.implicitWidth + 32)
    implicitHeight: 48
    checkable: false
    // Chips are tabs or choices: a tap on the selected one must keep it selected. A plain checkable button unchecks itself
    // and the `checked` binding does not run again, so nothing looked selected (and Accessible.checked was wrong) (R3U-21).
    // Auto-exclusive siblings cannot be unchecked by a click; the click handler changes the model.
    autoExclusive: true
    focusPolicy: Qt.StrongFocus
    hoverEnabled: false
    font.features: { "tnum": 1 }
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.checkable: checkable
    Accessible.checked: checked
    contentItem: Label {
        textFormat: Text.PlainText
        text: chip.text
        font: chip.font
        horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
        color: chip.checked ? Theme.highlightedText : Theme.text
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: height / 2
        color: chip.checked ? Theme.highlight : (chip.down ? Qt.alpha(Theme.text, 0.14) : "transparent")
        border.width: chip.visualFocus ? 2 : 1
        border.color: chip.checked ? Theme.highlight : Theme.separator
    }
}
