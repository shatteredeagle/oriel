// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The Aa sheet of the phone reader: size, typeface, theme, line spacing, margins and whether a tap anywhere goes forward.
// Size, typeface, theme and line spacing are the reader's own persisted settings; margins, tap behaviour and keep-screen-on
// are `prefs`. Brightness is the system's: no slider here.
BottomSheet {
    id: root
    property QtObject reader
    property QtObject prefs
    title: qsTr("Reading settings")
    contentHeight: col.implicitHeight + 16
    readonly property var themes: [{ k: "auto", t: qsTr("Auto") }, { k: "light", t: qsTr("Light") }, { k: "sepia", t: qsTr("Sepia") }, { k: "dark", t: qsTr("Dark") }]
    readonly property var spacings: [{ v: 115, t: qsTr("Tight") }, { v: 135, t: qsTr("Normal") }, { v: 165, t: qsTr("Loose") }]
    readonly property var margins: [{ k: "narrow", t: qsTr("Narrow") }, { k: "normal", t: qsTr("Normal") }, { k: "wide", t: qsTr("Wide") }]

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 12
        component Caption: Label {
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            color: Theme.secondaryText; font.pointSize: Theme.smallPt
            Accessible.role: Accessible.Heading
        }
        Caption { text: qsTr("Text size") }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 12
            NpChip { objectName: "smaller"; text: "A−"; implicitWidth: 64; enabled: root.reader && root.reader.fontSize > 8; onClicked: root.reader.stepFont(-1); Accessible.name: qsTr("Smaller text") }
            Label {
                textFormat: Text.PlainText
                objectName: "sizeLabel"
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("%1 pt").arg(root.reader ? Math.round(root.reader.fontSize) : 0)
                font.features: { "tnum": 1 }
                Accessible.name: qsTr("Text size %1 points").arg(root.reader ? Math.round(root.reader.fontSize) : 0)
            }
            NpChip { objectName: "larger"; text: "A+"; implicitWidth: 64; enabled: root.reader && root.reader.fontSize < 40; onClicked: root.reader.stepFont(1); Accessible.name: qsTr("Larger text") }
        }
        Caption { text: qsTr("Typeface") }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            NpChip { objectName: "familySerif"; Layout.fillWidth: true; text: qsTr("Serif"); font.family: "serif"; checkable: true; checked: root.reader && root.reader.fontFamily === "serif"; onClicked: root.reader.fontFamily = "serif" }
            NpChip { objectName: "familySans"; Layout.fillWidth: true; text: qsTr("Sans"); font.family: "sans-serif"; checkable: true; checked: root.reader && root.reader.fontFamily === "sans"; onClicked: root.reader.fontFamily = "sans" }
        }
        Caption { text: qsTr("Theme") }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Repeater {
                model: root.themes
                NpChip {
                    required property var modelData
                    objectName: "theme_" + modelData.k
                    Layout.fillWidth: true
                    implicitWidth: 40
                    text: modelData.t
                    checkable: true
                    checked: root.reader && root.reader.theme === modelData.k
                    onClicked: root.reader.theme = modelData.k
                }
            }
        }
        Caption { text: qsTr("Line spacing") }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Repeater {
                model: root.spacings
                NpChip {
                    required property var modelData
                    objectName: "spacing_" + modelData.v
                    Layout.fillWidth: true
                    implicitWidth: 40
                    text: modelData.t
                    checkable: true
                    checked: root.reader && root.reader.lineHeight !== undefined && Math.abs(root.reader.lineHeight - modelData.v) < 10
                    onClicked: root.reader.lineHeight = modelData.v
                }
            }
        }
        Caption { text: qsTr("Margins") }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            Repeater {
                model: root.margins
                NpChip {
                    required property var modelData
                    objectName: "margin_" + modelData.k
                    Layout.fillWidth: true
                    implicitWidth: 40
                    text: modelData.t
                    checkable: true
                    checked: root.prefs && root.prefs.readerMargin === modelData.k
                    onClicked: root.prefs.readerMargin = modelData.k
                }
            }
        }
        SheetSwitch {
            objectName: "tapForward"
            Layout.fillWidth: true
            text: qsTr("Tap anywhere to go forward")
            note: qsTr("Only the left edge goes back. Swiping still works both ways.")
            on: root.prefs && root.prefs.readerTapForward
            onFlipped: v => root.prefs.readerTapForward = v
        }
        SheetSwitch {
            objectName: "keepOn"
            Layout.fillWidth: true
            text: qsTr("Keep screen on while listening")
            note: qsTr("During Read Along and Listen. Plain reading uses the system timeout.")
            on: root.prefs && root.prefs.readerKeepScreenOn
            onFlipped: v => root.prefs.readerKeepScreenOn = v
        }
    }

    component SheetSwitch: AbstractButton {
        id: sw
        property string note
        property bool on: false
        signal flipped(bool value)
        implicitHeight: Math.max(56, swin.implicitHeight + 16)
        leftPadding: Theme.gutter; rightPadding: Theme.gutter
        Accessible.name: text + (note.length ? ", " + note : "")
        Accessible.role: Accessible.CheckBox
        Accessible.checkable: true
        Accessible.checked: on
        Accessible.onToggleAction: flipped(!on)
        onClicked: flipped(!on)
        background: Rectangle { color: sw.down ? Theme.hover : "transparent"; border.width: sw.visualFocus ? 2 : 0; border.color: Theme.highlight }
        contentItem: RowLayout {
            id: swin
            spacing: 12
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: sw.text; wrapMode: Text.Wrap; color: Theme.text; Accessible.ignored: true }
                Label { textFormat: Text.PlainText; visible: sw.note.length > 0; Layout.fillWidth: true; text: sw.note; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
            }
            Rectangle {
                Layout.preferredWidth: 52; Layout.preferredHeight: 32; radius: 16
                color: sw.on ? Theme.highlight : Theme.separator
                border.width: 2; border.color: sw.on ? Theme.highlight : Theme.secondaryText
                Rectangle {
                    width: 22; height: 22; radius: 11
                    y: 5; x: sw.on ? 25 : 5
                    color: sw.on ? Theme.highlightedText : Theme.secondaryText
                }
            }
        }
    }
}
