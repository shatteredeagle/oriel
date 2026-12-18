// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The ebook reader. All logic is in `reader` (abp::ReaderController, or mock/MockReader.qml): this file only shows the
// current page image, the chapter list and the display options, and forwards taps, swipes and keys.
Rectangle {
    id: root
    property QtObject reader
    property bool darkChrome: Theme.isDark
    signal closeRequested()
    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Reader")

    readonly property bool ready: reader !== null && reader.isOpen
    readonly property bool ebookOnly: reader !== null && reader.ebookOnly === true     // no audio: a plain ebook
    // lets the render harness and tests read what the page area measures
    readonly property alias stage: stage

    function syncViewport() {
        if (reader && stage.width > 0 && stage.height > 0)
            reader.setViewport(stage.width, stage.height, Screen.devicePixelRatio)
    }
    onVisibleChanged: {
        if (!reader) return
        if (visible) { syncViewport(); reader.openReader() } else reader.closeReader()
    }
    Binding { target: root.reader; property: "systemDark"; value: Theme.isDark; when: root.reader !== null }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- toolbar
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Layout.leftMargin: 8; Layout.rightMargin: 8
            spacing: 6
            Button {
                text: root.ebookOnly ? qsTr("Library") : qsTr("Now Playing")
                flat: true
                onClicked: root.closeRequested()
                Accessible.name: root.ebookOnly ? qsTr("Back to the library") : qsTr("Back to Now Playing")
            }
            Label {
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.reader ? root.reader.chapterTitle : ""
                elide: Text.ElideRight
                font.bold: true
                Accessible.role: Accessible.Heading
            }
            ReaderListen { id: listenBtn; reader: root.reader }   // text-to-speech: its own file
            Button {
                id: tocBtn
                text: qsTr("Contents")
                flat: true
                enabled: root.ready
                onClicked: tocPopup.opened ? tocPopup.close() : tocPopup.open()
                Accessible.name: qsTr("Chapter list")
            }
            Button {
                id: aaBtn
                text: qsTr("Aa")
                flat: true
                enabled: root.reader !== null
                onClicked: displayPopup.opened ? displayPopup.close() : displayPopup.open()
                Accessible.name: qsTr("Text size and theme")
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }

        // ---- page
        Rectangle {
            id: pageBg
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.reader ? root.reader.pageColor : Theme.base
            clip: true

            Item {
                id: stage
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: 20; anchors.bottomMargin: 16
                width: Math.max(120, Math.min(parent.width - 40, 720))
                onWidthChanged: root.syncViewport()
                onHeightChanged: root.syncViewport()
                Component.onCompleted: root.syncViewport()
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Page %1 of %2").arg(root.reader ? root.reader.page + 1 : 0).arg(root.reader ? root.reader.pageCount : 0)

                Image {
                    id: pageImage
                    visible: root.ready && root.reader.nativePage
                    anchors.fill: parent
                    source: visible ? "image://reader/page/" + root.reader.revision : ""
                    cache: false
                    asynchronous: false
                    fillMode: Image.PreserveAspectFit
                    horizontalAlignment: Image.AlignLeft
                    verticalAlignment: Image.AlignTop
                }
                Text {   // stand-in page for the mock reader
                    visible: root.ready && !root.reader.nativePage
                    anchors.fill: parent
                    text: visible ? root.reader.pageText : ""
                    color: root.reader ? root.reader.textColor : Theme.text
                    wrapMode: Text.Wrap
                    font.pointSize: root.reader ? root.reader.fontSize : 13
                    font.family: root.reader && root.reader.fontFamily === "sans" ? "sans-serif" : "serif"
                    elide: Text.ElideRight
                }

                TapHandler {
                    enabled: root.ready
                    onTapped: point => { if (point.position.x < stage.width * 0.3) root.reader.prevPage(); else root.reader.nextPage() }
                }
                DragHandler {
                    id: swipe
                    enabled: root.ready
                    target: null
                    xAxis.enabled: true
                    yAxis.enabled: false
                    onActiveChanged: {
                        if (active) return
                        if (swipe.translation.x < -50) root.reader.nextPage()
                        else if (swipe.translation.x > 50) root.reader.prevPage()
                    }
                }
                WheelHandler {
                    id: wheel
                    enabled: root.ready
                    property real acc: 0
                    onWheel: event => {
                        acc += event.angleDelta.y
                        if (acc <= -120) { acc = 0; root.reader.nextPage() }
                        else if (acc >= 120) { acc = 0; root.reader.prevPage() }
                    }
                }
            }

            // opening, errors
            Column {
                anchors.centerIn: parent
                spacing: 10
                visible: !root.ready
                BusyIndicator { anchors.horizontalCenter: parent.horizontalCenter; running: root.reader !== null && root.reader.busy; visible: running }
                Label {
                    width: Math.min(360, pageBg.width - 40)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.reader && root.reader.status.length ? root.reader.status : qsTr("Opening the book…")
                    color: root.reader ? root.reader.textColor : Theme.text
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }
        // ---- footer
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Layout.leftMargin: 12; Layout.rightMargin: 12
            spacing: 8
            Label {
                text: root.ready ? qsTr("Page %1 of %2").arg(root.reader.page + 1).arg(root.reader.pageCount) : ""
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
            Label {
                visible: root.ready && root.reader.warning !== undefined && root.reader.warning.length > 0
                text: root.reader && root.reader.warning ? root.reader.warning : ""
                color: Theme.error
                font.pointSize: Theme.smallPt
                elide: Text.ElideRight
                Layout.maximumWidth: 360
            }
            Label {
                visible: root.ready && root.ebookOnly
                text: qsTr("%1% read").arg(Math.round(root.reader.readProgress * 100))
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
            Label {
                visible: root.ready && root.reader.following
                text: qsTr("Following the audio")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Item { Layout.fillWidth: true }
            Button {
                id: jumpBtn
                visible: root.ready && !root.ebookOnly && !root.reader.following
                text: qsTr("Jump to audio")
                highlighted: true
                onClicked: root.reader.jumpToAudio()
                Accessible.name: qsTr("Jump to the page the audiobook is on")
            }
            Button {
                id: playHereBtn
                visible: root.ready && !root.ebookOnly
                enabled: root.ready && root.reader.canPlayFromHere
                text: qsTr("Play from here")
                onClicked: root.reader.playFromHere()
                Accessible.name: qsTr("Play the audiobook from the top of this page")
            }
        }
    }

    // arrows and page keys, only while this page is the one showing
    Shortcut { sequences: ["Left", "PgUp"]; enabled: root.visible && root.ready; onActivated: root.reader.prevPage() }
    Shortcut { sequences: ["Right", "PgDown"]; enabled: root.visible && root.ready; onActivated: root.reader.nextPage() }
    Shortcut { sequences: ["Ctrl+="]; enabled: root.visible && root.reader !== null; onActivated: root.reader.stepFont(1) }
    Shortcut { sequences: ["Ctrl+-"]; enabled: root.visible && root.reader !== null; onActivated: root.reader.stepFont(-1) }
    Shortcut { sequences: ["Escape"]; enabled: root.visible; onActivated: root.closeRequested() }

    Popup {
        id: tocPopup
        parent: Overlay.overlay
        x: Math.max(8, root.mapToItem(null, root.width - width - 8, 0).x)
        y: root.mapToItem(null, 0, 46).y
        width: Math.min(360, root.width - 16)
        height: Math.min(440, root.height - 60)
        padding: 4
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ListView {
            id: tocList
            anchors.fill: parent
            clip: true
            model: root.reader ? root.reader.toc : []
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Chapters")
            onVisibleChanged: if (visible) {
                for (var i = 0; i < count; ++i)
                    if (root.reader.toc[i].spine === root.reader.chapterSpine) { positionViewAtIndex(i, ListView.Center); break }
            }
            delegate: ItemDelegate {
                id: row
                required property int index
                required property var modelData
                readonly property bool current: modelData.spine === root.reader.chapterSpine
                width: tocList.width
                height: 34
                leftPadding: 10 + 14 * Math.min(2, modelData.level)
                text: modelData.title
                font.bold: current
                highlighted: current
                Accessible.name: qsTr("Go to %1").arg(modelData.title)
                onClicked: { root.reader.goToToc(index); tocPopup.close() }
            }
        }
    }

    Popup {
        id: displayPopup
        parent: Overlay.overlay
        x: Math.max(8, root.mapToItem(null, root.width - width - 8, 0).x)
        y: root.mapToItem(null, 0, 46).y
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
                Button { text: qsTr("A−"); onClicked: root.reader.stepFont(-1); Accessible.name: qsTr("Smaller text") }
                Label {
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 pt").arg(root.reader ? Math.round(root.reader.fontSize) : 0)
                    font.features: { "tnum": 1 }
                }
                Button { text: qsTr("A+"); onClicked: root.reader.stepFont(1); Accessible.name: qsTr("Larger text") }
            }
            RowLayout {
                spacing: 0
                ButtonGroup { id: famGroup }
                Button {
                    Layout.fillWidth: true; text: qsTr("Serif"); checkable: true; ButtonGroup.group: famGroup
                    checked: root.reader && root.reader.fontFamily === "serif"
                    onClicked: root.reader.fontFamily = "serif"
                }
                Button {
                    Layout.fillWidth: true; text: qsTr("Sans"); checkable: true; ButtonGroup.group: famGroup
                    checked: root.reader && root.reader.fontFamily === "sans"
                    onClicked: root.reader.fontFamily = "sans"
                }
            }
            RowLayout {
                spacing: 0
                ButtonGroup { id: themeGroup }
                Repeater {
                    model: [{ k: "auto", n: qsTr("Auto") }, { k: "light", n: qsTr("Light") }, { k: "sepia", n: qsTr("Sepia") }, { k: "dark", n: qsTr("Dark") }]
                    Button {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.n
                        checkable: true
                        ButtonGroup.group: themeGroup
                        checked: root.reader && root.reader.theme === modelData.k
                        onClicked: root.reader.theme = modelData.k
                    }
                }
            }
            CheckBox {
                text: qsTr("Highlight the sentence being read")
                checked: root.reader && root.reader.highlight
                onToggled: root.reader.highlight = checked
                Accessible.name: qsTr("Highlight the sentence being read")
            }
        }
    }
}
