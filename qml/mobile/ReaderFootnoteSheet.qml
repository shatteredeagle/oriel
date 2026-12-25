// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// A footnote shown over the page, without leaving it. "Go to note" jumps to where the note lives (Back returns).
BottomSheet {
    id: root
    property string text: ""
    title: qsTr("Footnote")
    contentHeight: col.implicitHeight + 16
    signal goToNote()
    ColumnLayout {
        id: col
        width: parent.width
        spacing: 12
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            text: root.text
            wrapMode: Text.Wrap
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Footnote: %1").arg(root.text)
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Item { Layout.fillWidth: true }
            Button { objectName: "noteGo"; Layout.minimumHeight: Theme.touchMin; text: qsTr("Go to note"); onClicked: { root.goToNote(); root.close() } Accessible.name: qsTr("Go to where the note is in the book") }
            Button { Layout.minimumHeight: Theme.touchMin; text: qsTr("Close"); highlighted: true; palette.dark: Theme.highlight; onClicked: root.close(); Accessible.name: qsTr("Close the footnote") }
        }
    }
}
