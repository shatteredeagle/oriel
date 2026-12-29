// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Quick sound picker for Now Playing: the audiobook EQ presets (docs/eq.md). The choice is the same one as Settings >
// Playback > Sound (there is no per-book override yet), so it also applies to every other book. Picking closes the sheet.
// Content of a bottom sheet, like SpeedSheet: the host sizes it by implicitHeight.
Item {
    id: root
    property QtObject player
    property QtObject prefs          // unused; the sheets of Now Playing are all opened with the same props
    property var win: null
    signal closeRequested()

    implicitHeight: col.implicitHeight + 24
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Sound")

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 4 }
        spacing: 0
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.bottomMargin: 4
            text: qsTr("Sound")
            font.weight: Font.DemiBold
            font.pointSize: Theme.basePt * 1.15
            Accessible.role: Accessible.Heading
        }
        EqPresetList {
            objectName: "eqPresetList"
            Layout.fillWidth: true
            player: root.player
            onPicked: root.closeRequested()
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.topMargin: 8
            text: qsTr("Applies to every book. The presets are a starting point: try one at your usual volume.")
            wrapMode: Text.Wrap
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
    }
}
