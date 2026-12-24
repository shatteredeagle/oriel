// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// A note for a highlight: used to add a highlight with a note (new) and to edit or remove a saved one.
//   saved(text)   Save was pressed        removed()   Remove was pressed (only when `removable`)
BottomSheet {
    id: root
    property string quote: ""
    property string note: ""
    property bool removable: false
    title: removable ? qsTr("Highlight") : qsTr("Add a note")
    contentHeight: col.implicitHeight + 16
    signal saved(string text)
    signal removed()
    readonly property alias field: field
    ColumnLayout {
        id: col
        width: parent.width
        spacing: 10
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            visible: root.quote.length > 0
            text: "“" + root.quote + "”"
            wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight
            color: Theme.secondaryText
            Accessible.name: qsTr("Highlighted text: %1").arg(root.quote)
        }
        TextArea {
            id: field
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.minimumHeight: 96
            text: root.note
            wrapMode: Text.Wrap
            placeholderText: qsTr("Note")
            Accessible.name: qsTr("Note for the highlight")
            Accessible.role: Accessible.EditableText
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Button {
                visible: root.removable
                Layout.minimumHeight: Theme.touchMin
                text: qsTr("Remove")
                onClicked: { root.removed(); root.close() }
                Accessible.name: qsTr("Remove this highlight")
            }
            Item { Layout.fillWidth: true }
            Button { Layout.minimumHeight: Theme.touchMin; text: qsTr("Cancel"); flat: true; onClicked: root.close() }
            Button { objectName: "noteSave"; Layout.minimumHeight: Theme.touchMin; text: qsTr("Save"); highlighted: true; palette.dark: Theme.highlight; onClicked: { root.saved(field.text); root.close() } }
        }
    }
}
