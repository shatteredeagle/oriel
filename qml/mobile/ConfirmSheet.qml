// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Confirmation as a bottom sheet (touch replacement for a modal Dialog): a title, one sentence, a full-width
// destructive action and Cancel. Use:
//   var s = win.openSheet(confirmC, { title: qsTr("Remove all downloads?"), message: "...", confirmText: qsTr("Remove All") })
//   s.confirmed.connect(function () { ... })
BottomSheet {
    id: root
    property string message: ""
    property string confirmText: qsTr("OK")
    property string cancelText: qsTr("Cancel")
    signal confirmed()
    contentHeight: col.implicitHeight + 16
    ColumnLayout {
        id: col
        width: parent.width
        spacing: 12
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            text: root.message
            wrapMode: Text.Wrap
            color: Theme.secondaryText
        }
        Button {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.minimumHeight: Theme.touchMin
            text: root.confirmText
            highlighted: true
            palette.dark: Theme.highlight     // Basic fills a highlighted button with palette.dark (separator grey here): white on grey
            Accessible.name: root.confirmText
            onClicked: { root.confirmed(); root.close() }
        }
        Button {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.minimumHeight: Theme.touchMin
            text: root.cancelText
            flat: true
            Accessible.name: root.cancelText
            onClicked: root.close()
        }
    }
}
