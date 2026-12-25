// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Up next in <series>: <title>" with Play and Dismiss, shown when the loaded book has played to its end
// (player.finished) and the library knows the next book of its series (library.nextInSeries). It is part of the
// layout, not an overlay: it never covers the transport, the action tiles or the "Marked finished" notice.
// player.finished drops by itself on the next load, seek or play, which hides the prompt; Dismiss hides it until then.
Rectangle {
    id: root
    objectName: "upNextPrompt"
    property QtObject player
    property QtObject library

    property bool dismissed: false
    property int _rev: 0                          // bumped when the library changes: the series may have gained a book
    readonly property var next: {
        _rev
        var n = null
        if (player && player.finished === true && library && typeof library.nextInSeries === "function" && player.bookId)
            n = library.nextInSeries(String(player.bookId))
        return n && n.bookId ? n : ({})
    }
    readonly property bool wanted: !!next.bookId && !dismissed
    visible: wanted
    Connections {
        target: root.player
        ignoreUnknownSignals: true
        function onFinishedChanged() { root.dismissed = false }
        function onBookIdChanged() { root.dismissed = false }
    }
    Connections {
        target: root.library
        ignoreUnknownSignals: true
        function onModelReset() { root._rev++ }
        function onRowsInserted() { root._rev++ }
    }
    // the next book's own load clears player.finished; nothing else to undo here
    function play() {
        var id = String(next.bookId)
        player.loadBook(id)
        player.play()
    }

    readonly property string text: qsTr("Up next in %1: %2").arg(next.series || "").arg(next.title || "")
    implicitHeight: col.implicitHeight + 24
    radius: 10
    color: Theme.base
    border.color: Theme.highlight
    border.width: 1
    Accessible.role: Accessible.Pane
    Accessible.name: root.text

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 12 }
        spacing: 8
        Label {
            objectName: "upNextText"
            Layout.fillWidth: true
            text: root.text
            textFormat: Text.PlainText   // a series and a title from the server
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Item { Layout.fillWidth: true }
            Button {
                objectName: "upNextDismiss"
                text: qsTr("Dismiss")
                flat: true
                hoverEnabled: false
                Accessible.name: qsTr("Dismiss the next book suggestion")
                onClicked: root.dismissed = true
            }
            Button {
                objectName: "upNextPlay"
                text: qsTr("Play")
                highlighted: true
                hoverEnabled: false
                Accessible.name: qsTr("Play the next book, %1").arg(root.next.title || "")
                onClicked: root.play()
            }
        }
    }
}
