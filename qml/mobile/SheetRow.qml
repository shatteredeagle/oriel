// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// One tappable row of a bottom sheet: optional glyph, text, optional check mark. 56 dp high.
ItemDelegate {
    id: row
    property string glyph
    property bool selected: false
    property bool destructive: false
    implicitHeight: 56
    leftPadding: 16; rightPadding: 16; topPadding: 0; bottomPadding: 0
    Accessible.name: text
    Accessible.role: Accessible.Button
    Accessible.checked: selected
    background: Rectangle { color: row.pressed ? Theme.hover : "transparent" }
    contentItem: RowLayout {
        spacing: 16
        Glyph {
            visible: row.glyph.length > 0
            Layout.preferredWidth: 22; Layout.preferredHeight: 22
            name: row.glyph; stroke: 1.8
            color: row.destructive ? Theme.error : Theme.text
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: row.text
            elide: Text.ElideRight
            color: row.destructive ? Theme.error : Theme.text
        }
        Glyph {
            visible: row.selected
            Layout.preferredWidth: 22; Layout.preferredHeight: 22
            name: "check"; stroke: 2.2; color: Theme.highlight
        }
    }
}
