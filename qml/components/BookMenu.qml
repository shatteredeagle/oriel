// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "Fmt.js" as Fmt

// Context menu for one book (right click or the Menu key).
//   menu.book = { bookId, title, author, series }; menu.popup()
Menu {
    id: menu
    width: 290
    property var book: ({ bookId: "", title: "", author: "", series: "" })
    property QtObject downloads         // may be null: download entries disappear
    property int revision: downloads && downloads.revision !== undefined ? downloads.revision : 0
    readonly property string dlState: { revision; return downloads && book.bookId ? downloads.stateOf(book.bookId) : "" }
    readonly property var authorNames: Fmt.authors(book.author)
    readonly property string seriesLabel: Fmt.seriesName(book.series)
    signal play(string bookId)
    signal showFiltered(string kind, string value)

    MenuItem { text: qsTr("Play"); onTriggered: menu.play(menu.book.bookId) }
    MenuSeparator { visible: menu.downloads !== null; height: visible ? implicitHeight : 0 }
    MenuItem {
        visible: menu.downloads && (menu.dlState === "" || menu.dlState === "failed")
        height: visible ? implicitHeight : 0
        text: menu.dlState === "failed" ? qsTr("Retry Download") : qsTr("Download")
        onTriggered: menu.downloads.download(menu.book.bookId)
    }
    MenuItem {
        visible: menu.downloads && (menu.dlState === "queued" || menu.dlState === "downloading")
        height: visible ? implicitHeight : 0
        text: qsTr("Cancel Download")
        onTriggered: menu.downloads.cancel(menu.book.bookId)
    }
    MenuItem {
        visible: menu.downloads && menu.dlState === "done"
        height: visible ? implicitHeight : 0
        text: qsTr("Remove Download")
        onTriggered: menu.downloads.remove(menu.book.bookId)
    }
    MenuSeparator {}
    MenuItem {
        visible: menu.authorNames.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Show Books by %1").arg(menu.authorNames[0])
        onTriggered: menu.showFiltered("author", menu.authorNames[0])
    }
    MenuItem {
        visible: menu.seriesLabel.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Show Series “%1”").arg(menu.seriesLabel)
        onTriggered: menu.showFiltered("series", menu.seriesLabel)
    }
}
