// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// Large cover and metadata on the left; chapters and bookmarks on the right.
// Narrow windows switch to one column with Chapters / Bookmarks tabs.
Rectangle {
    id: root
    property QtObject player
    property QtObject downloads            // may be null
    property QtObject reader               // may be null; the Read button needs reader.available
    property QtObject library              // may be null; says whether the loaded book also has an ebook
    property var notify: null              // (text, actionText, callback) -> the window's Undo notice
    signal readRequested()
    signal markFinishedRequested(string bookId, bool finished, string title)   // "Mark as finished / not finished" for the loaded book
    property int _rev: 0
    readonly property bool canMark: library !== null && typeof library.markFinished === "function" && player.bookId !== undefined && String(player.bookId) !== ""
    readonly property bool bookFinished: { _rev; return canMark && typeof library.isFinishedBook === "function" && library.isFinishedBook(String(player.bookId)) }
    Connections {       // the flag lives in the model: re-read it when a row changes
        target: root.library
        ignoreUnknownSignals: true
        function onDataChanged() { root._rev++ }
        function onModelReset() { root._rev++ }
        function onRowsInserted() { root._rev++ }
    }
    signal ebookReadRequested(string bookId)   // read the ebook of the loaded book, without following the audio
    readonly property bool hasEbook: library !== null && typeof library.hasEbook === "function" && player.bookId !== undefined
                                     && player.bookId !== "" && library.hasEbook(String(player.bookId))
    // the ebook may be a companion item of its own: downloads and reading use its id
    readonly property string ebookItemId: hasEbook ? (typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(String(player.bookId)) : String(player.bookId)) : ""
    readonly property string ebookDlKey: hasEbook && downloads && downloads.ebookKey ? downloads.ebookKey(ebookItemId) : ""
    readonly property string ebookDlState: { var r = downloads ? downloads.revision : 0; return ebookDlKey && downloads ? downloads.stateOf(ebookDlKey) : "" }
    readonly property string dlState: { var r = downloads ? downloads.revision : 0; return downloads && player.bookId ? downloads.stateOf(player.bookId) : "" }
    readonly property bool compact: width < 820
    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Now Playing")

    EmptyState {
        anchors.fill: parent
        visible: !root.player.hasBook
        heading: qsTr("Nothing is playing")
        body: qsTr("Open a book from your library to start listening.")
    }

    // ---- shared pieces ------------------------------------------------
    component Meta: ColumnLayout {
        spacing: 3
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: Fmt.cleanTitle(root.player.title)
            font.pointSize: root.compact ? Theme.basePt * 1.25 : Theme.titlePt
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: Fmt.authors(root.player.author).join(", ")
            elide: Text.ElideRight
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            visible: root.player.narrator.length > 0
            text: qsTr("Narrated by %1").arg(root.player.narrator)
            color: Theme.secondaryText
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            font.pointSize: Theme.smallPt
        }
        Label {
            textFormat: Text.PlainText
            visible: root.reader !== null && !root.reader.available && root.reader.status.length > 0
            Layout.fillWidth: true
            Layout.topMargin: 6
            text: root.reader ? root.reader.status : ""
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            wrapMode: Text.Wrap
        }
        ThinProgress {
            Layout.fillWidth: true
            Layout.topMargin: 10
            value: root.player.durationSec > 0 ? root.player.positionSec / root.player.durationSec : 0
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Chapter %1 of %2 · %3 left")
                  .arg(root.player.chapterIndex + 1).arg(root.player.chapterCount)
                  .arg(Fmt.duration(Math.max(0, root.player.durationSec - root.player.positionSec)))
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
        RowLayout {
            visible: root.hasEbook
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 6
            Glyph {
                Layout.preferredWidth: 14; Layout.preferredHeight: 14
                name: "ebook"; stroke: 2; color: Theme.secondaryText
            }
            Label {
                textFormat: Text.PlainText
                text: root.ebookDlState === "done" ? qsTr("Ebook available offline") : qsTr("Has an ebook")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Read")
                onClicked: root.ebookReadRequested(root.ebookItemId)
                Accessible.name: qsTr("Read the ebook of this book, without audio")
                ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: qsTr("Read the ebook; the audio does not move the page")
            }
        }
        UpNextPrompt {
            Layout.fillWidth: true
            Layout.topMargin: 10
            player: root.player
            library: root.library
        }
        RowLayout {
            visible: root.canMark
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 6
            Glyph {
                visible: root.bookFinished
                Layout.preferredWidth: 14; Layout.preferredHeight: 14
                name: "check"; stroke: 2.4; color: Theme.highlight
            }
            Label {
                textFormat: Text.PlainText
                visible: root.bookFinished
                text: qsTr("Finished")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Item { Layout.fillWidth: true }
            Button {
                objectName: "nowPlayingMarkFinished"
                text: root.bookFinished ? qsTr("Mark as not finished") : qsTr("Mark as finished")
                flat: root.bookFinished
                onClicked: root.markFinishedRequested(String(root.player.bookId), !root.bookFinished, root.player.title)
                Accessible.name: root.bookFinished ? qsTr("Mark this book as not finished") : qsTr("Mark this book as finished")
            }
        }
        RowLayout {
            visible: root.downloads !== null && player.bookId !== undefined && player.bookId !== ""
            Layout.fillWidth: true
            Layout.topMargin: 8
            spacing: 6
            Glyph {
                visible: root.dlState === "done"
                Layout.preferredWidth: 14; Layout.preferredHeight: 14
                name: "download"; stroke: 2.2; color: Theme.secondaryText
            }
            Label {
                textFormat: Text.PlainText
                visible: root.dlState !== ""
                text: root.dlState === "done" ? qsTr("Downloaded") : root.dlState === "failed" ? qsTr("Download failed") : qsTr("Downloading…")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Item { Layout.fillWidth: true }
            Button {
                visible: root.dlState !== "downloading" && root.dlState !== "queued"
                text: root.dlState === "done" ? qsTr("Remove Download") : root.dlState === "failed" ? qsTr("Retry") : qsTr("Download")
                flat: root.dlState === "done"
                onClicked: root.dlState === "done" ? removeDl.ask(root.player.bookId, root.player.title) : root.downloads.download(root.player.bookId)
                Accessible.name: root.dlState === "done" ? qsTr("Remove downloaded copy of this book") : qsTr("Download this book to this device")
            }
        }
    }

    RemoveDownloadDialog { id: removeDl; downloads: root.downloads }

    Component {
        id: chapterList
        ChapterList { player: root.player }
    }

    Component {
        id: bookmarkList
        BookmarkList { player: root.player; notify: root.notify }
    }

    // ---- wide ---------------------------------------------------------
    RowLayout {
        visible: root.player.hasBook && !root.compact
        anchors.fill: parent
        anchors.margins: 28
        spacing: 36

        // Scrolls: with an ebook, a finished flag and a download row the actions run past a short window and slid under the
        // transport bar (R3U-17).
        Flickable {
            id: leftScroll
            objectName: "nowPlayingLeftScroll"
            Layout.preferredWidth: Math.min(340, root.width * 0.34)
            Layout.maximumWidth: 340
            Layout.fillHeight: true
            contentWidth: width
            contentHeight: leftCol.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar { }
            ColumnLayout {
                id: leftCol
                width: leftScroll.width
                spacing: 18
                CoverImage {
                    Layout.fillWidth: true
                    Layout.preferredHeight: width
                    title: root.player.title; author: root.player.author; source: root.player.coverUrl
                    radius: 6
                }
                Meta { Layout.fillWidth: true }
            }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
            Label {
                textFormat: Text.PlainText
                Layout.leftMargin: 12
                text: qsTr("Chapters")
                font.bold: true
                font.pointSize: Theme.smallPt
                color: Theme.secondaryText
            }
            Loader {
                Layout.fillWidth: true
                Layout.fillHeight: true
                sourceComponent: chapterList
                active: root.player.hasBook && !root.compact
            }
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }
            Loader {
                Layout.fillWidth: true
                Layout.preferredHeight: 168
                sourceComponent: bookmarkList
                active: root.player.hasBook && !root.compact
            }
        }
    }

    // ---- compact ------------------------------------------------------
    ColumnLayout {
        visible: root.player.hasBook && root.compact
        anchors.fill: parent
        anchors.margins: 16
        spacing: 12
        Flickable {
            id: topScroll
            objectName: "nowPlayingTopScroll"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(topRow.implicitHeight, Math.max(120, root.height * 0.5))
            contentWidth: width
            contentHeight: topRow.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.VerticalFlick
            ScrollBar.vertical: ScrollBar { }
            RowLayout {
                id: topRow
                width: topScroll.width
                spacing: 14
                CoverImage {
                    Layout.preferredWidth: 104; Layout.preferredHeight: 104
                    Layout.alignment: Qt.AlignTop
                    title: root.player.title; author: root.player.author; source: root.player.coverUrl
                    radius: 4
                }
                Meta { Layout.fillWidth: true; Layout.alignment: Qt.AlignTop }
            }
        }
        // two-segment switch: Chapters | Bookmarks
        RowLayout {
            id: tabs
            property int currentIndex: 0
            Layout.fillWidth: true
            spacing: 0
            ButtonGroup { id: tabGroup }
            // AbstractButton, not Button: the native macOS/Windows styles refuse custom contentItem/background on Button
            component Segment: AbstractButton {
                id: seg
                Layout.fillWidth: true
                checkable: true
                focusPolicy: Qt.StrongFocus
                contentItem: Label {
                    textFormat: Text.PlainText
                    text: seg.text
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    color: seg.checked ? Theme.highlightedText : seg.palette.buttonText
                    font.weight: seg.checked ? Font.DemiBold : Font.Normal
                }
                background: Rectangle {
                    radius: 4
                    color: seg.checked ? Theme.highlight : (seg.hovered ? Theme.hover : seg.palette.button)
                    border.width: seg.visualFocus ? 2 : 1
                    border.color: seg.visualFocus ? Theme.highlightedText : Theme.separator
                }
            }
            Segment {
                text: qsTr("Chapters")
                checked: tabs.currentIndex === 0
                ButtonGroup.group: tabGroup
                onClicked: tabs.currentIndex = 0
                Accessible.name: qsTr("Chapters tab")
            }
            Segment {
                text: qsTr("Bookmarks")
                checked: tabs.currentIndex === 1
                ButtonGroup.group: tabGroup
                onClicked: tabs.currentIndex = 1
                Accessible.name: qsTr("Bookmarks tab")
            }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabs.currentIndex
            Loader { sourceComponent: chapterList; active: root.player.hasBook && root.compact }
            Loader { sourceComponent: bookmarkList; active: root.player.hasBook && root.compact }
        }
    }
}
