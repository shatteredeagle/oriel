// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The reader's overflow ("..." in the top bar): Mark as finished / Mark as not finished for the book being read.
// `ebookItem` is the ABS item the reader has open; the library resolves its entry (a merged title has two items).
BottomSheet {
    id: root
    property var win
    property string ebookItem
    readonly property QtObject library: win && win.library ? win.library : null
    readonly property bool finished: !!library && typeof library.isFinishedBook === "function" && library.isFinishedBook(ebookItem)
    title: qsTr("This book")
    contentHeight: col.implicitHeight + 16
    ColumnLayout {
        id: col
        width: parent.width
        spacing: 0
        SheetRow {
            objectName: "readerMarkFinished"
            Layout.fillWidth: true
            glyph: "check"
            text: root.finished ? qsTr("Mark as not finished") : qsTr("Mark as finished")
            onClicked: {
                var w = root.win, id = root.ebookItem, want = !root.finished
                root.close()
                if (w && typeof w.markFinished === "function") w.markFinished(id, want, "")
            }
        }
    }
}
