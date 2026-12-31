// SPDX-License-Identifier: MIT
import QtQuick
import "../components"
import QtQuick.Controls
import QtQuick.Layouts

// Playback speed (design 4.5): presets 0.75 to 2.0 from Prefs.rates plus 2.5 and 3.0, and a
// slider in 0.05 steps. The speed is remembered per book (Prefs.setRateFor); new books start at
// the default from Settings. Content of a bottom sheet: the host sizes it by implicitHeight.
Item {
    id: root
    property QtObject player
    property QtObject prefs
    property var win: null
    property QtObject cast: null              // while casting the device limits the speed to 2x
    property var soundOpener: null            // opens the Sound sheet (Now Playing); the row is hidden without it
    signal closeRequested()

    readonly property real minRate: 0.5
    readonly property bool casting: cast !== null && cast !== undefined && cast.state === "connected"
    readonly property real maxRate: casting ? 2.0 : 3.0
    readonly property var allPresets: prefs ? prefs.rates.concat(prefs.extraRates) : [0.75, 1, 1.25, 1.5, 1.75, 2, 2.5, 3]
    readonly property var presets: allPresets.filter(function (r) { return r <= maxRate + 0.001 })
    readonly property real current: player ? player.rate : 1
    readonly property real defaultRate: prefs ? prefs.defaultRate : 1
    readonly property string eqName: {
        var l = player && player.eqPresets ? player.eqPresets : []
        for (var i = 0; i < l.length; ++i) if (l[i].id === player.eqPreset) return l[i].name
        return qsTr("Off")
    }

    function round05(r) { return Math.round(Math.max(minRate, Math.min(maxRate, r)) * 20) / 20 }
    // set the speed now and remember it for this book
    function apply(r) {
        r = round05(r)
        player.setRate(r)
        if (prefs && player.bookId) prefs.setRateFor(player.bookId, r)
    }
    function rateText(r) { return (Math.round(r * 100) / 100).toFixed(2).replace(/0$/, "").replace(/\.0$/, ".0") + "×" }

    implicitHeight: col.implicitHeight + 24
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Playback speed")

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 12
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Playback speed")
            font.weight: Font.DemiBold
            font.pointSize: Theme.basePt * 1.15
            Accessible.role: Accessible.Heading
        }
        Label {
            textFormat: Text.PlainText
            Layout.alignment: Qt.AlignHCenter
            text: root.rateText(root.current)
            font.pointSize: Theme.largePt
            font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
            Accessible.name: qsTr("Current speed %1").arg(text)
        }
        Slider {
            id: slider
            objectName: "speedSlider"
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            from: root.minRate; to: root.maxRate; stepSize: 0.05
            snapMode: Slider.SnapAlways
            value: root.current
            Accessible.name: qsTr("Speed")
            Accessible.description: root.rateText(root.current)
            onMoved: root.apply(value)
        }
        GridLayout {
            Layout.fillWidth: true
            columns: 4
            columnSpacing: 8; rowSpacing: 8
            Repeater {
                model: root.presets
                NpChip {
                    required property real modelData
                    Layout.fillWidth: true
                    text: root.rateText(modelData)
                    checked: Math.abs(root.current - modelData) < 0.001
                    Accessible.name: qsTr("Speed %1").arg(text)
                    onClicked: root.apply(modelData)
                }
            }
        }
        Label {
            objectName: "castSpeedNote"
            visible: root.casting
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Speed is limited to 2x while casting.")
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            wrapMode: Text.Wrap
        }
        // the Sound (EQ) picker is one tap away from here as well: on a phone with the ebook and Finished tiles shown, the
        // action row has no room for a Sound tile
        Button {
            objectName: "speedSoundRow"
            visible: root.soundOpener !== null && root.player && root.player.eqSupported
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            flat: true
            hoverEnabled: false
            text: qsTr("Sound: %1").arg(root.eqName) // plain-ok: preset name
            Accessible.name: qsTr("Sound, %1. Open the sound presets").arg(root.eqName)
            onClicked: { root.closeRequested(); root.soundOpener() }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Remembered for this book")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                wrapMode: Text.Wrap
            }
            Button {
                text: qsTr("Reset to %1").arg(root.rateText(root.defaultRate)) // plain-ok: formatted number
                flat: true
                Layout.preferredHeight: 48
                hoverEnabled: false
                enabled: Math.abs(root.current - root.defaultRate) > 0.001
                onClicked: root.apply(root.defaultRate)
            }
        }
    }
}
