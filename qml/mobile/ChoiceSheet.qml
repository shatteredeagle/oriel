// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Pick one of a few options, as a bottom sheet (replaces a desktop ComboBox on the phone).
//   var s = win.openSheet(choiceC, { title: qsTr("Skip back"), options: [{ text: "15 s", value: 15 }, ...], current: 15 })
//   s.picked.connect(function (v) { ... })
BottomSheet {
    id: root
    property var options: []                  // [{ text, value }]
    property var current
    signal picked(var value)
    contentHeight: list.contentHeight
    ListView {
        id: list
        anchors.fill: parent
        model: root.options
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        Accessible.role: Accessible.List
        Accessible.name: root.title
        delegate: ItemDelegate {
            required property var modelData
            readonly property bool chosen: modelData.value === root.current
            width: ListView.view.width
            height: Theme.touchMin + 8
            leftPadding: Theme.gutter; rightPadding: Theme.gutter
            Accessible.name: chosen ? qsTr("%1, selected").arg(modelData.text) : modelData.text
            onClicked: { root.picked(modelData.value); root.close() }
            contentItem: RowLayout {
                Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: modelData.text; elide: Text.ElideRight; color: Theme.text; font.weight: chosen ? Font.DemiBold : Font.Normal; Accessible.ignored: true }
                Glyph { visible: chosen; Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "check"; color: Theme.highlight }
            }
            background: Rectangle { color: down ? Theme.hover : "transparent" }
        }
    }
}
