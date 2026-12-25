// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// "Listen to any ebook" on the phone: start, pause and stop the text-to-speech reader, its speed, voice and the stop at the
// end of the chapter. All logic is `reader.tts`. The page keeps the screen on while this speaks (ReaderPage).
BottomSheet {
    id: root
    property QtObject reader
    readonly property QtObject tts: reader && reader.tts ? reader.tts : null
    title: qsTr("Listen")
    contentHeight: col.implicitHeight + 16
    ColumnLayout {
        id: col
        width: parent.width
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Button {
                objectName: "listenToggle"
                Layout.fillWidth: true
                Layout.minimumHeight: Theme.touchMin
                highlighted: true
                palette.dark: Theme.highlight     // Basic fills a highlighted button with palette.dark (separator grey here): white on grey
                text: root.tts && root.tts.speaking ? qsTr("Pause") : root.tts && root.tts.paused ? qsTr("Resume") : qsTr("Read from this page")
                onClicked: root.tts.toggle()
                Accessible.name: root.tts && root.tts.speaking ? qsTr("Pause reading aloud") : root.tts && root.tts.paused ? qsTr("Resume reading aloud") : qsTr("Start reading aloud from the top of this page")
            }
            Button {
                objectName: "listenStop"
                Layout.minimumHeight: Theme.touchMin
                text: qsTr("Stop")
                enabled: root.tts !== null && root.tts.active
                onClicked: root.tts.stop()
                Accessible.name: qsTr("Stop reading aloud")
            }
        }
        Label { textFormat: Text.PlainText; Layout.leftMargin: Theme.gutter; text: qsTr("Speed"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.role: Accessible.Heading }
        Slider {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.minimumHeight: Theme.touchMin
            from: -1; to: 1; stepSize: 0.1
            value: root.tts ? root.tts.rate : 0
            onMoved: root.tts.rate = value
            Accessible.name: qsTr("Speaking speed")
        }
        SheetRow {
            Layout.fillWidth: true
            visible: root.tts !== null && root.tts.voices.length > 0
            text: root.tts && root.tts.voice.length ? qsTr("Voice: %1").arg(root.tts.voice) : qsTr("Voice")
            onClicked: {
                // cycle to the next installed voice: a list of two or three is common, a full chooser is not worth a sheet
                var v = root.tts.voices, i = v.indexOf(root.tts.voice)
                root.tts.voice = v[(i + 1) % v.length]
            }
            Accessible.name: qsTr("Voice %1, tap for the next voice").arg(root.tts ? root.tts.voice : "")
        }
        SheetRow {
            Layout.fillWidth: true
            text: qsTr("Stop at the end of the chapter")
            selected: root.tts !== null && root.tts.stopAtChapterEnd
            onClicked: root.tts.stopAtChapterEnd = !root.tts.stopAtChapterEnd
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            visible: root.tts !== null && root.tts.error.length > 0
            wrapMode: Text.Wrap
            text: root.tts ? root.tts.error : ""
            color: Theme.error
            font.pointSize: Theme.smallPt
        }
    }
}
