// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Content of the Sort bottom sheet: the six desktop sort keys, then the direction.
// Hosted by MobileWindow.openSheet(); choosing something calls `apply(key, descending)` and closes the sheet.
Item {
    id: root
    property var win
    property int sortKey: 0
    property bool sortDescending: false
    property var apply: function (key, descending) {}
    signal closeRequested()
    readonly property var names: [qsTr("Title"), qsTr("Author"), qsTr("Series"), qsTr("Date Added"), qsTr("Progress"), qsTr("Duration")]
    implicitHeight: col.implicitHeight
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Sort")

    function choose(key, descending) {
        apply(key, descending)
        closeRequested()
        if (win && typeof win.closeSheet === "function") win.closeSheet()
    }

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 0
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 16; Layout.topMargin: 8; Layout.bottomMargin: 4
            text: qsTr("Sort by")
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
        Repeater {
            model: root.names
            SheetRow {
                required property int index
                required property string modelData
                objectName: "sortKey" + index
                Layout.fillWidth: true
                text: modelData
                selected: root.sortKey === index
                onClicked: root.choose(index, root.sortDescending)
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.topMargin: 4; height: 1; color: Theme.separator }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 16; Layout.topMargin: 8; Layout.bottomMargin: 4
            text: qsTr("Direction")
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
        SheetRow {
            objectName: "sortAscending"
            Layout.fillWidth: true
            text: qsTr("Ascending")
            glyph: "up"
            selected: !root.sortDescending
            onClicked: root.choose(root.sortKey, false)
        }
        SheetRow {
            objectName: "sortDescending"
            Layout.fillWidth: true
            text: qsTr("Descending")
            glyph: "down"
            selected: root.sortDescending
            onClicked: root.choose(root.sortKey, true)
        }
        Item { Layout.preferredHeight: 8 }
    }
}
