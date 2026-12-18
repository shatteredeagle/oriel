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
    signal readRequested()
    signal ebookReadRequested(string bookId)   // read the ebook of the loaded book, without following the audio
    readonly property bool hasEbook: library !== null && typeof library.hasEbook === "function" && player.bookId !== undefined
                                     && player.bookId !== "" && library.hasEbook(String(player.bookId))
    // the ebook may be a companion item of its own: downloads and reading use its id
    readonly property string ebookItemId: hasEbook ? (typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(String(player.bookId)) : String(player.bookId)) : ""
    readonly property string ebookDlKey: hasEbook && downloads && downloads.ebookKey ? downloads.ebookKey(ebookItemId) : ""
    readonly property string ebookDlState: { var r = downloads ? downloads.revision : 0; return ebookDlKey && downloads ? downloads.stateOf(ebookDlKey) : "" }
    readonly property string dlState: { var r = downloads ? downloads.revision : 0; return downloads && player.bookId ? downloads.stateOf(player.bookId) : "" }
    readonly property bool compact: width < 820
    readonly property bool hasBookmarks: player.bookmarks !== undefined && player.addBookmark !== undefined
                                         && player.removeBookmark !== undefined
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
            Layout.fillWidth: true
            text: Fmt.cleanTitle(root.player.title)
            font.pointSize: root.compact ? Theme.basePt * 1.25 : Theme.titlePt
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        Label {
            Layout.fillWidth: true
            text: Fmt.authors(root.player.author).join(", ")
            elide: Text.ElideRight
        }
        Label {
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
                onClicked: root.dlState === "done" ? root.downloads.remove(root.player.bookId) : root.downloads.download(root.player.bookId)
                Accessible.name: root.dlState === "done" ? qsTr("Remove downloaded copy of this book") : qsTr("Download this book to this device")
            }
        }
    }

    Component {
        id: chapterList
        ListView {
            id: cl
            clip: true
            model: root.player.chapters
            currentIndex: root.player.chapterIndex
            keyNavigationEnabled: true
            activeFocusOnTab: true
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Chapters")
            function center() { positionViewAtIndex(Math.max(0, currentIndex), ListView.Center) }
            Component.onCompleted: Qt.callLater(center)
            onHeightChanged: if (!moving && !dragging) Qt.callLater(center)
            onVisibleChanged: if (visible) Qt.callLater(center)
            Connections {
                target: root.player
                function onChapterIndexChanged() {
                    if (!cl.moving && !cl.dragging) cl.positionViewAtIndex(cl.currentIndex, ListView.Contain)
                }
            }
            Keys.onReturnPressed: root.player.seekToChapter(currentIndex)
            delegate: ItemDelegate {
                id: ch
                required property int index
                required property string title
                required property double startSec
                required property double endSec
                readonly property bool isCurrent: index === root.player.chapterIndex
                readonly property bool played: index < root.player.chapterIndex
                width: cl.width
                height: 34
                leftPadding: 12; rightPadding: 12
                topPadding: 0; bottomPadding: 0
                Accessible.name: qsTr("Chapter %1, %2, %3").arg(index + 1).arg(title).arg(Fmt.duration(endSec - startSec))
                Accessible.selected: isCurrent
                onClicked: root.player.seekToChapter(index)
                background: Rectangle {
                    radius: 5
                    color: ch.isCurrent ? Theme.highlight : (ch.hovered ? Theme.hover : "transparent")
                }
                contentItem: RowLayout {
                    spacing: 10
                    readonly property color fg: ch.isCurrent ? Theme.highlightedText : (ch.played ? Theme.secondaryText : Theme.text)
                    readonly property color fg2: ch.isCurrent ? Qt.alpha(Theme.highlightedText, 0.85) : Theme.secondaryText
                    Label {
                        Layout.preferredWidth: 28
                        text: ch.index + 1
                        horizontalAlignment: Text.AlignRight
                        color: parent.fg2
                        font.features: { "tnum": 1 }
                    }
                    Label { Layout.fillWidth: true; text: ch.title; elide: Text.ElideRight; color: parent.fg; font.bold: ch.isCurrent }
                    Label {
                        text: Fmt.duration(ch.endSec - ch.startSec)
                        color: parent.fg2
                        font.pointSize: Theme.smallPt
                        font.features: { "tnum": 1 }
                    }
                }
            }
        }
    }

    Component {
        id: bookmarkList
        ColumnLayout {
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                Layout.leftMargin: 12; Layout.rightMargin: 4
                Label {
                    text: qsTr("Bookmarks")
                    font.bold: true
                    font.pointSize: Theme.smallPt
                    color: Theme.secondaryText
                    Layout.fillWidth: true
                    Accessible.role: Accessible.Heading
                }
                Button {
                    visible: root.hasBookmarks
                    text: qsTr("Add Bookmark")
                    flat: true
                    onClicked: root.player.addBookmark()
                    Accessible.name: qsTr("Add bookmark at current position")
                    ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: qsTr("Add bookmark at %1 (Ctrl+B)").arg(Fmt.clock(root.player.positionSec))
                }
            }
            ListView {
                id: bl
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 90
                clip: true
                model: root.player.bookmarks
                keyNavigationEnabled: true
                activeFocusOnTab: true
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Bookmarks")
                Keys.onReturnPressed: if (currentItem && !currentItem.editing) root.player.seek(currentItem.timeSec)
                Keys.onDeletePressed: if (currentItem) root.player.removeBookmark(currentIndex)
                Keys.onPressed: event => { if (event.key === Qt.Key_F2 && currentItem) { currentItem.startEdit(); event.accepted = true } }
                Menu {
                    id: bmMenu
                    property int row: -1
                    MenuItem { text: qsTr("Go to Bookmark"); onTriggered: root.player.seek(root.player.bookmarks.get(bmMenu.row).timeSec) }
                    MenuItem { text: qsTr("Rename…"); onTriggered: { bl.currentIndex = bmMenu.row; bl.currentItem.startEdit() } }
                    MenuSeparator {}
                    MenuItem { text: qsTr("Delete"); onTriggered: root.player.removeBookmark(bmMenu.row) }
                }
                delegate: ItemDelegate {
                    id: bm
                    required property int index
                    required property string title
                    required property double timeSec
                    property bool editing: false
                    readonly property bool sel: ListView.isCurrentItem && bl.activeFocus
                    function startEdit() { editing = true; editor.text = title; editor.forceActiveFocus(); editor.selectAll() }
                    width: bl.width
                    height: 34
                    leftPadding: 12; rightPadding: 6
                    topPadding: 0; bottomPadding: 0
                    Accessible.name: qsTr("Bookmark %1 at %2").arg(title).arg(Fmt.clock(timeSec))
                    Accessible.selected: ListView.isCurrentItem
                    onClicked: { bl.currentIndex = index; bl.forceActiveFocus(); root.player.seek(timeSec) }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: { bl.currentIndex = bm.index; bmMenu.row = bm.index; bmMenu.popup() }
                    }
                    background: Rectangle {
                        radius: 5
                        color: bm.sel ? Theme.highlight : (bm.hovered ? Theme.hover : "transparent")
                    }
                    contentItem: RowLayout {
                        spacing: 10
                        Glyph { name: "bookmark"; Layout.preferredWidth: 15; Layout.preferredHeight: 15; color: bm.sel ? Theme.highlightedText : Theme.secondaryText }
                        Label {
                            visible: !bm.editing
                            Layout.fillWidth: true
                            text: bm.title; elide: Text.ElideRight
                            color: bm.sel ? Theme.highlightedText : Theme.text
                        }
                        TextField {
                            id: editor
                            visible: bm.editing
                            Layout.fillWidth: true
                            Layout.preferredHeight: 26
                            selectByMouse: true
                            Accessible.name: qsTr("Bookmark name")
                            onAccepted: { root.player.renameBookmark(bm.index, text); bm.editing = false; bl.forceActiveFocus() }
                            Keys.onEscapePressed: { bm.editing = false; bl.forceActiveFocus() }
                            onActiveFocusChanged: if (!activeFocus && bm.editing) bm.editing = false
                        }
                        Label {
                            text: Fmt.clock(bm.timeSec)
                            color: bm.sel ? Qt.alpha(Theme.highlightedText, 0.85) : Theme.secondaryText
                            font.pointSize: Theme.smallPt; font.features: { "tnum": 1 }
                        }
                        GlyphButton {
                            visible: (bm.hovered || bm.sel) && !bm.editing
                            glyph: "close"; glyphSize: 12
                            implicitWidth: 26; implicitHeight: 26
                            tip: qsTr("Delete bookmark %1").arg(bm.title)
                            onClicked: root.player.removeBookmark(bm.index)
                        }
                    }
                }
                Label {
                    anchors.centerIn: parent
                    visible: bl.count === 0
                    width: parent.width - 32
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.hasBookmarks ? qsTr("No bookmarks yet. Press Ctrl+B to mark this spot.") : qsTr("Bookmarks are not available yet.")
                    color: Theme.secondaryText
                }
            }
        }
    }

    // ---- wide ---------------------------------------------------------
    RowLayout {
        visible: root.player.hasBook && !root.compact
        anchors.fill: parent
        anchors.margins: 28
        spacing: 36

        ColumnLayout {
            Layout.preferredWidth: Math.min(340, root.width * 0.34)
            Layout.maximumWidth: 340
            Layout.alignment: Qt.AlignTop
            spacing: 18
            CoverImage {
                Layout.fillWidth: true
                Layout.preferredHeight: width
                title: root.player.title; author: root.player.author; source: root.player.coverUrl
                radius: 6
            }
            Meta { Layout.fillWidth: true }
            Item { Layout.fillHeight: true }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 10
            Label {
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
        RowLayout {
            Layout.fillWidth: true
            spacing: 14
            CoverImage {
                Layout.preferredWidth: 104; Layout.preferredHeight: 104
                Layout.alignment: Qt.AlignTop
                title: root.player.title; author: root.player.author; source: root.player.coverUrl
                radius: 4
            }
            Meta { Layout.fillWidth: true; Layout.alignment: Qt.AlignTop }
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
