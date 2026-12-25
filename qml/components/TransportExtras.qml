// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// Speed, sleep timer, read along, volume, chapter menu.
RowLayout {
    id: root
    property QtObject player
    property QtObject reader              // ReaderController or null
    signal readRequested()
    property int sleepDefault: 30         // minutes, 0 = end of chapter
    property var rates: [0.75, 1.0, 1.25, 1.5, 1.75, 2.0]
    spacing: 2
    readonly property alias volumeButton: volumeBtn
    readonly property alias volumePopup: volumePopup

    function rateText(r) { return (Math.round(r * 100) / 100) + "×" }

    ToolButton {
        id: speed
        text: root.rateText(root.player.rate) // plain-ok: formatted number
        font.features: { "tnum": 1 }
        implicitWidth: 52; implicitHeight: 36
        Accessible.name: qsTr("Playback speed %1").arg(text)
        ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: qsTr("Playback speed ([ and ])")
        onClicked: speedMenu.popup(0, -speedMenu.implicitHeight - 4)
        Menu {
            id: speedMenu
            Repeater {
                model: root.rates
                MenuItem {
                    required property real modelData
                    text: root.rateText(modelData) // plain-ok: formatted number
                    checkable: true
                    checked: Math.abs(root.player.rate - modelData) < 0.001
                    onTriggered: root.player.setRate(modelData)
                }
            }
        }
    }
    ToolButton {
        id: sleep
        implicitHeight: 36
        implicitWidth: sleepRow.implicitWidth + 16
        checked: root.player.sleepRemainingSec > 0
        Accessible.name: root.player.sleepRemainingSec > 0
                         ? qsTr("Sleep timer, %1 left").arg(Fmt.clock(root.player.sleepRemainingSec))
                         : qsTr("Sleep timer")
        ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: qsTr("Sleep timer (Ctrl+T)")
        onClicked: sleepMenu.popup(0, -sleepMenu.implicitHeight - 4)
        contentItem: Row {
            id: sleepRow
            spacing: 6
            Glyph {
                name: "moon"; width: 18; height: 18
                color: sleep.checked ? sleep.palette.highlight : sleep.palette.buttonText
                anchors.verticalCenter: parent.verticalCenter
            }
            Label {
                textFormat: Text.PlainText
                visible: root.player.sleepRemainingSec > 0
                text: Fmt.clock(root.player.sleepRemainingSec)
                color: sleep.palette.highlight
                font.features: { "tnum": 1 }
                anchors.verticalCenter: parent.verticalCenter
            }
        }
        Menu {
            id: sleepMenu
            Repeater {
                model: [15, 30, 45, 60]
                MenuItem {
                    required property int modelData
                    text: root.sleepDefault === modelData ? qsTr("%1 minutes (default)").arg(modelData) : qsTr("%1 minutes").arg(modelData) // plain-ok: integer minutes
                    onTriggered: root.player.startSleep(modelData)
                }
            }
            MenuItem { text: root.sleepDefault === 0 ? qsTr("End of chapter (default)") : qsTr("End of chapter"); onTriggered: root.player.startSleepEndOfChapter() }
            MenuSeparator {}
            MenuItem {
                text: qsTr("Turn off")
                enabled: root.player.sleepRemainingSec > 0
                onTriggered: root.player.cancelSleep()
            }
        }
    }
    GlyphButton {
        id: readBtn
        visible: root.reader !== null && root.reader.available
        glyph: "readalong"; glyphSize: 18
        tip: qsTr("Read Along")
        Accessible.description: qsTr("Open the ebook and follow the audio")
        ToolTip.text: qsTr("Read Along: open the ebook and follow the audio")
        onClicked: root.readRequested()
    }
    GlyphButton {
        id: volumeBtn
        glyph: root.player.muted || root.player.volume <= 0 ? "vol-muted"
             : root.player.volume < 0.34 ? "vol-low"
             : root.player.volume < 0.67 ? "vol-med" : "vol-high"
        glyphSize: 18
        checked: volumePopup.opened
        tip: qsTr("Volume")
        Accessible.description: root.player.muted ? qsTr("Muted") : qsTr("%1 percent").arg(Math.round(root.player.volume * 100))
        ToolTip.text: qsTr("Volume (M mutes)")
        onClicked: volumePopup.opened ? volumePopup.close() : volumePopup.open()
        // 5% per wheel notch, also with the popup closed
        WheelHandler {
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (event) => {
                const dir = event.angleDelta.y > 0 ? 1 : event.angleDelta.y < 0 ? -1 : 0
                if (dir !== 0) root.player.setVolume(Math.round((root.player.volume + dir * 0.05) * 20) / 20)
            }
        }
        VolumePopup {
            id: volumePopup
            player: root.player
            x: Math.round((volumeBtn.width - width) / 2)
            y: -height - 6
            onClosed: volumeBtn.forceActiveFocus()
        }
    }
    GlyphButton {
        id: chapterBtn
        glyph: "chapters"; glyphSize: 18
        tip: qsTr("Chapters")
        enabled: root.player.chapterCount > 0
        onClicked: chapterPopup.opened ? chapterPopup.close() : chapterPopup.open()
        ChapterPopup {
            id: chapterPopup
            player: root.player
            x: chapterBtn.width - width
            y: -height - 6
        }
    }
}
