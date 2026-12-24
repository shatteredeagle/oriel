// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Content of the library switcher sheet: one row per server library. Shown from the Library title
// when there are two or more libraries (`session.libraries`, roles id and name).
Item {
    id: root
    property var win
    property var libraries            // model with roles id, name
    property string currentId
    property var apply: function (id) {}
    signal closeRequested()
    implicitHeight: col.implicitHeight
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Libraries")

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 0
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 16; Layout.topMargin: 8; Layout.bottomMargin: 4
            text: qsTr("Library")
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
        Repeater {
            model: root.libraries
            SheetRow {
                required property var model      // roles id and name ("id" cannot be a property name)
                Layout.fillWidth: true
                text: model.name
                selected: root.currentId === model.id
                onClicked: {
                    root.apply(model.id)
                    root.closeRequested()
                    if (root.win && typeof root.win.closeSheet === "function") root.win.closeSheet()
                }
            }
        }
        Item { Layout.preferredHeight: 8 }
    }
}
