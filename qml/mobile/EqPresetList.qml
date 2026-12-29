// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The audiobook EQ presets as a radio list: name, then a one-line description. Used by Settings > Playback > Sound
// and by the Now Playing sound sheet, so both read the same. The choice is player.eqPreset (remembered by the core).
// Rows are at least Theme.touchMin high; each reads "<name>, <description>, selected" to a screen reader.
ColumnLayout {
    id: root
    property QtObject player
    signal picked(string id)
    spacing: 0
    Accessible.role: Accessible.RadioButton === undefined ? Accessible.Grouping : Accessible.Grouping
    Accessible.name: qsTr("Sound")

    Repeater {
        model: root.player ? root.player.eqPresets : []
        delegate: ColumnLayout {
            id: rowItem
            required property var modelData
            required property int index
            readonly property bool chosen: root.player && root.player.eqPreset === modelData.id
            Layout.fillWidth: true
            spacing: 0
            Rectangle {
                visible: rowItem.index > 0
                Layout.fillWidth: true; Layout.leftMargin: Theme.gutter; Layout.preferredHeight: 1
                color: Theme.separator
            }
            AbstractButton {
                id: btn
                objectName: "eqPreset_" + rowItem.modelData.id
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(Theme.touchMin + 8, inner.implicitHeight + 16)
                leftPadding: Theme.gutter; rightPadding: Theme.gutter
                checkable: false
                focusPolicy: Qt.StrongFocus
                Accessible.role: Accessible.RadioButton
                Accessible.name: rowItem.modelData.name + ", " + rowItem.modelData.description
                Accessible.checkable: true
                Accessible.checked: rowItem.chosen
                Accessible.onPressAction: btn.clicked()
                onClicked: { if (root.player) root.player.eqPreset = rowItem.modelData.id; root.picked(rowItem.modelData.id) }
                background: Rectangle {
                    color: btn.down ? Theme.hover : "transparent"
                    border.width: btn.visualFocus ? 2 : 0
                    border.color: Theme.highlight
                }
                contentItem: RowLayout {
                    id: inner
                    spacing: 12
                    // radio mark: ring, filled when chosen
                    Rectangle {
                        Layout.preferredWidth: 22; Layout.preferredHeight: 22
                        Layout.alignment: Qt.AlignVCenter
                        radius: 11
                        color: "transparent"
                        border.width: 2
                        border.color: rowItem.chosen ? Theme.highlight : Theme.secondaryText
                        Rectangle {
                            anchors.centerIn: parent
                            width: 10; height: 10; radius: 5
                            visible: rowItem.chosen
                            color: Theme.highlight
                        }
                        Accessible.ignored: true
                    }
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: rowItem.modelData.name
                            color: Theme.text
                            font.weight: rowItem.chosen ? Font.DemiBold : Font.Normal
                            wrapMode: Text.Wrap
                            Accessible.ignored: true
                        }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: rowItem.modelData.description
                            color: Theme.secondaryText
                            font.pointSize: Theme.smallPt
                            wrapMode: Text.Wrap
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
