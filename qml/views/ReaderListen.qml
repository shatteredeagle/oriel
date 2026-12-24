// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// "Listen to any ebook": a toolbar button and its popup (start / pause / stop, speed, voice, stop at the end of the
// chapter). All logic is in `reader.tts` (abp::TtsReader, or the stand-in in mock/MockReader.qml). The button is not
// there at all unless the book is a plain ebook and the build has a speech engine.
Button {
    id: btn
    property QtObject reader
    readonly property QtObject tts: reader && reader.tts ? reader.tts : null
    readonly property bool listenReady: tts !== null && reader.ebookOnly === true && reader.isOpen && tts.available === true

    visible: tts !== null && reader.ebookOnly === true && tts.available === true
    enabled: listenReady
    flat: true
    highlighted: tts !== null && tts.active
    text: tts !== null && tts.speaking ? qsTr("Listening") : tts !== null && tts.paused ? qsTr("Paused") : qsTr("Listen")
    onClicked: pop.opened ? pop.close() : pop.open()
    Accessible.name: qsTr("Listen: read this book aloud")

    // Space pauses and resumes once speech has been started
    Shortcut {
        sequences: ["Space"]
        enabled: btn.visible && btn.tts !== null && btn.tts.active && !pop.opened
        onActivated: btn.tts.toggle()
    }

    Popup {
        id: pop
        parent: Overlay.overlay
        x: Math.max(8, btn.mapToItem(null, btn.width - width, 0).x)
        y: btn.mapToItem(null, 0, btn.height + 2).y
        width: 300
        padding: 14
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            RowLayout {
                spacing: 8
                Button {
                    id: playBtn
                    Layout.fillWidth: true
                    highlighted: true
                    enabled: btn.listenReady
                    text: btn.tts && btn.tts.speaking ? qsTr("Pause") : btn.tts && btn.tts.paused ? qsTr("Resume") : qsTr("Read from this page")
                    onClicked: btn.tts.toggle()
                    Accessible.name: btn.tts && btn.tts.speaking ? qsTr("Pause reading aloud") : btn.tts && btn.tts.paused ? qsTr("Resume reading aloud") : qsTr("Start reading aloud from the top of this page")
                }
                Button {
                    id: stopBtn
                    text: qsTr("Stop")
                    enabled: btn.tts !== null && btn.tts.active
                    onClicked: btn.tts.stop()
                    Accessible.name: qsTr("Stop reading aloud")
                }
            }
            Label { textFormat: Text.PlainText; text: qsTr("Speed"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
            Slider {
                id: rateSlider
                Layout.fillWidth: true
                from: -1; to: 1; stepSize: 0.1
                value: btn.tts ? btn.tts.rate : 0
                onMoved: btn.tts.rate = value
                Accessible.name: qsTr("Speaking speed")
            }
            Label { textFormat: Text.PlainText; text: qsTr("Voice"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; visible: voiceBox.count > 0 }
            ComboBox {
                id: voiceBox
                Layout.fillWidth: true
                visible: count > 0
                model: btn.tts ? btn.tts.voices : []
                currentIndex: btn.tts ? Math.max(0, model.indexOf(btn.tts.voice)) : 0
                onActivated: btn.tts.voice = currentText
                Accessible.name: qsTr("Voice")
            }
            CheckBox {
                id: chapterEnd
                text: qsTr("Stop at the end of the chapter")
                checked: btn.tts !== null && btn.tts.stopAtChapterEnd
                onToggled: btn.tts.stopAtChapterEnd = checked
                Accessible.name: qsTr("Stop at the end of the chapter")
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: btn.tts !== null && btn.tts.error.length > 0
                wrapMode: Text.Wrap
                text: btn.tts ? btn.tts.error : ""
                color: Theme.error
                font.pointSize: Theme.smallPt
            }
        }
    }
}
