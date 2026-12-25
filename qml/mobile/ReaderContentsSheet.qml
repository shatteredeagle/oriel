// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Contents, bookmarks and highlights of the open book: one tall bottom sheet with three tabs (design section 9). The same
// data as the desktop popup; a tap goes there and closes the sheet.
BottomSheet {
    id: root
    property QtObject reader
    property var notify: null                // (text, actionText, callback): the snackbar with Undo
    function removeAnnotation(id, isHighlight) {
        if (isHighlight) reader.removeHighlight(id); else reader.removeBookmark(id)
        if (notify && typeof reader.restoreRemoved === "function")
            notify(isHighlight ? qsTr("Highlight removed") : qsTr("Bookmark removed"), qsTr("Undo"), function () { reader.restoreRemoved(id) })
    }
    property int tab: 0                      // 0 Chapters, 1 Bookmarks, 2 Highlights
    title: qsTr("Contents")
    contentHeight: 4000
    readonly property alias tocList: tocList
    readonly property alias bookmarkList: bmList
    readonly property alias highlightList: hlList

    ColumnLayout {
        anchors.fill: parent
        spacing: 0
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.bottomMargin: 8
            spacing: 8
            NpChip { Layout.fillWidth: true; objectName: "tabChapters"; text: qsTr("Chapters"); checkable: true; checked: root.tab === 0; onClicked: root.tab = 0 }
            NpChip { Layout.fillWidth: true; objectName: "tabBookmarks"; text: qsTr("Bookmarks"); checkable: true; checked: root.tab === 1; onClicked: root.tab = 1 }
            NpChip { Layout.fillWidth: true; objectName: "tabHighlights"; text: qsTr("Highlights"); checkable: true; checked: root.tab === 2; onClicked: root.tab = 2 }
        }
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.tab
            ListView {
                id: tocList
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.reader ? root.reader.toc : []
                header: ItemDelegate {
                    objectName: "startOfStory"
                    width: ListView.view.width
                    height: visible ? Theme.touchMin + 8 : 0
                    visible: !!root.reader && root.reader.canGoToStart === true
                    leftPadding: Theme.gutter; rightPadding: Theme.gutter
                    Accessible.name: qsTr("Start of story")
                    onClicked: { root.reader.goToStart(); root.close() }
                    contentItem: Label { textFormat: Text.PlainText; text: qsTr("Start of story"); elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; color: Theme.highlight; font.weight: Font.DemiBold; Accessible.ignored: true }
                    background: Rectangle { color: parent.down ? Theme.hover : "transparent" }
                }
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Chapters")
                Component.onCompleted: Qt.callLater(function () {
                    for (var i = 0; i < count; ++i) if (root.reader && model[i].spine === root.reader.chapterSpine) { positionViewAtIndex(i, ListView.Center); break }
                })
                delegate: ItemDelegate {
                    required property var modelData
                    required property int index
                    readonly property bool current: root.reader && modelData.spine === root.reader.chapterSpine && (modelData.fragment === "" || modelData.fragment === undefined)
                    width: ListView.view.width
                    height: Theme.touchMin + 8
                    leftPadding: Theme.gutter + (modelData.level || 0) * 16; rightPadding: Theme.gutter
                    Accessible.name: current ? qsTr("%1, current chapter").arg(modelData.title) : modelData.title
                    onClicked: { root.reader.goToToc(index); root.close() }
                    contentItem: Label { textFormat: Text.PlainText; text: modelData.title; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; color: Theme.text; font.weight: current ? Font.DemiBold : Font.Normal; Accessible.ignored: true }
                    background: Rectangle { color: current ? Theme.hover : (down ? Theme.hover : "transparent") }
                }
            }
            ListView {
                id: bmList
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.reader ? root.reader.bookmarks : []
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Bookmarks")
                Label {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent; visible: bmList.count === 0
                    width: parent.width - 2 * Theme.gutter; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("No bookmarks yet. Tap the bookmark button on a page to add one."); color: Theme.secondaryText
                }
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    spacing: 0
                    ItemDelegate {
                        Layout.fillWidth: true
                        implicitHeight: 64
                        leftPadding: Theme.gutter
                        Accessible.name: qsTr("Bookmark in %1: %2").arg(modelData.chapter).arg(modelData.snippet)
                        onClicked: { root.reader.goToBookmark(modelData.id); root.close() }
                        contentItem: Column {
                            spacing: 2
                            Label { textFormat: Text.PlainText; width: parent.width; text: modelData.chapter; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; elide: Text.ElideRight; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; width: parent.width; text: modelData.snippet; elide: Text.ElideRight; color: Theme.secondaryText; Accessible.ignored: true }
                        }
                    }
                    IconButton { glyph: "trash"; tip: qsTr("Remove bookmark"); onClicked: root.removeAnnotation(modelData.id, false) }
                }
            }
            ListView {
                id: hlList
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.reader ? root.reader.highlights : []
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Highlights")
                Label {
                    textFormat: Text.PlainText
                    anchors.centerIn: parent; visible: hlList.count === 0
                    width: parent.width - 2 * Theme.gutter; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: qsTr("No highlights yet. Press and hold a word, then choose Highlight."); color: Theme.secondaryText
                }
                delegate: RowLayout {
                    required property var modelData
                    width: ListView.view.width
                    spacing: 0
                    ItemDelegate {
                        Layout.fillWidth: true
                        implicitHeight: 72
                        leftPadding: Theme.gutter
                        Accessible.name: qsTr("Highlight in %1: %2").arg(modelData.chapter).arg(modelData.text)
                        onClicked: { root.reader.goToHighlight(modelData.id); root.close() }
                        contentItem: Column {
                            spacing: 2
                            Label { textFormat: Text.PlainText; width: parent.width; text: modelData.chapter; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; elide: Text.ElideRight; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; width: parent.width; text: modelData.text; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; visible: modelData.note.length > 0; width: parent.width; text: modelData.note; elide: Text.ElideRight; color: Theme.secondaryText; font.italic: true; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                        }
                    }
                    IconButton { glyph: "trash"; tip: qsTr("Remove highlight"); onClicked: root.removeAnnotation(modelData.id, true) }
                }
            }
        }
    }
}
