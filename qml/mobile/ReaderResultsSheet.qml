// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Search results of the open book as a tall bottom sheet: chapter and a snippet per match; a tap goes to the match.
BottomSheet {
    id: root
    property QtObject reader
    title: reader && reader.searchCount > 0
        ? qsTr("%1 matches").arg(reader.searchCount) + (reader.searchTruncated ? "+" : "")
        : (reader && reader.searchRunning ? qsTr("Searching…") : qsTr("Search results"))
    contentHeight: 4000
    readonly property alias list: list
    ListView {
        id: list
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: root.reader ? root.reader.searchResults : []
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Search results")
        Label {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: list.count === 0 && root.reader && !root.reader.searchRunning
            text: qsTr("No matches"); color: Theme.secondaryText
        }
        delegate: ItemDelegate {
            id: row
            required property var modelData
            width: ListView.view.width
            height: 64
            leftPadding: Theme.gutter; rightPadding: Theme.gutter
            highlighted: root.reader && root.reader.searchCurrent === modelData.index
            Accessible.name: qsTr("Go to match in %1").arg(modelData.chapter)
            onClicked: { root.reader.goToMatch(modelData.index); root.close() }
            contentItem: Column {
                spacing: 2
                Label { textFormat: Text.PlainText; width: parent.width; text: row.modelData.chapter; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; elide: Text.ElideRight; Accessible.ignored: true }
                Label { width: parent.width; text: row.modelData.html; textFormat: Text.StyledText; elide: Text.ElideRight; maximumLineCount: 1; Accessible.ignored: true }
            }
        }
    }
}
