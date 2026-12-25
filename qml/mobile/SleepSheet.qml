// SPDX-License-Identifier: MIT
import QtQuick
import "../components"
import QtQuick.Controls
import QtQuick.Layouts
import "../components/Fmt.js" as Fmt

// Sleep timer (design 4.5): 15, 30, 45, 60 minutes, end of chapter, custom, and Cancel while a
// timer runs. The player pauses at zero and fades the volume out over the last seconds itself.
Item {
    id: root
    property QtObject player
    property QtObject prefs
    property var win: null
    signal closeRequested()

    readonly property bool active: player !== null && player.sleepRemainingSec > 0
    // what this sheet last started; the player does not say whether the timer is end-of-chapter
    property bool endOfChapter: false
    property bool customOpen: false

    function startMinutes(m) { endOfChapter = false; player.startSleep(m); close() }
    function startChapter() { endOfChapter = true; player.startSleepEndOfChapter(); close() }
    function cancel() { endOfChapter = false; player.cancelSleep(); close() }
    function close() { closeRequested(); if (win && typeof win.closeSheet === "function") win.closeSheet() }

    implicitHeight: col.implicitHeight + 24
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Sleep timer")

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 12
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Sleep timer")
            font.weight: Font.DemiBold
            font.pointSize: Theme.basePt * 1.15
            Accessible.role: Accessible.Heading
        }
        // running state and Cancel
        RowLayout {
            Layout.fillWidth: true
            visible: root.active
            spacing: 12
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.endOfChapter ? qsTr("Pausing at the end of the chapter, in %1").arg(Fmt.clock(root.player.sleepRemainingSec))
                                        : qsTr("Pausing in %1").arg(Fmt.clock(root.player.sleepRemainingSec))
                wrapMode: Text.Wrap
                font.features: { "tnum": 1 }
            }
            Button {
                id: cancelBtn
                text: qsTr("Cancel timer")
                Layout.preferredHeight: 48
                hoverEnabled: false
                onClicked: root.cancel()
            }
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 2
            columnSpacing: 8; rowSpacing: 8
            Repeater {
                model: [15, 30, 45, 60]
                NpChip {
                    required property int modelData
                    Layout.fillWidth: true
                    text: qsTr("%1 minutes").arg(modelData)
                    onClicked: root.startMinutes(modelData)
                }
            }
            NpChip {
                Layout.fillWidth: true
                text: qsTr("End of chapter")
                onClicked: root.startChapter()
            }
            NpChip {
                Layout.fillWidth: true
                text: qsTr("Custom…")
                checkable: true
                checked: root.customOpen
                onClicked: root.customOpen = !root.customOpen
            }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.customOpen
            spacing: 8
            SpinBox {
                id: custom
                objectName: "customSleep"
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                from: 1; to: 600; stepSize: 5
                editable: true
                value: root.prefs && root.prefs.sleepMinutes > 0 ? root.prefs.sleepMinutes : 20
                Accessible.name: qsTr("Custom sleep timer in minutes")
                textFromValue: function (v) { return qsTr("%1 min").arg(v) }
                valueFromText: function (t) { return parseInt(t) || 1 }
            }
            Button {
                text: qsTr("Start")
                Layout.preferredHeight: 48
                hoverEnabled: false
                onClicked: root.startMinutes(custom.value)
            }
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("The volume fades out before playback pauses.")
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            wrapMode: Text.Wrap
        }
    }
}
