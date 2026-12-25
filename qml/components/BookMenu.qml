// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "Fmt.js" as Fmt

// Context menu for one book (right click or the Menu key).
//   menu.book = { bookId, title, author, series, finished }; menu.popup()
Menu {
    id: menu
    width: 290
    // ebookItemId: the ABS item holding the ebook (a companion item, or the same one); empty means bookId
    property var book: ({ bookId: "", title: "", author: "", series: "", ebookItemId: "" })
    property QtObject downloads         // may be null: download entries disappear
    property bool ebookOnly: false      // no audio: "Read" instead of "Play"; downloads are the ebook file
    property bool canMark: false        // the model can mark a book (not) finished: adds "Mark as finished" / "Mark as not finished"
    property bool hasEbook: false       // the entry has an ebook as well: adds "Read" (plain ebook, no audio follow) and "Read Along"
    property int revision: downloads && downloads.revision !== undefined ? downloads.revision : 0
    // An ebook-only item downloads its ebook; an audiobook downloads its audio, and its ebook has its own entries below.
    readonly property string ebookItem: book.ebookItemId ? book.ebookItemId : book.bookId
    readonly property string dlKey: ebookOnly ? ebookKeyOf(ebookItem) : book.bookId
    readonly property string ebookDlKey: hasEbook && !ebookOnly ? ebookKeyOf(ebookItem) : ""
    function ebookKeyOf(id) { return downloads && downloads.ebookKey ? downloads.ebookKey(id) : "" }
    readonly property string dlState: { revision; return downloads && dlKey ? downloads.stateOf(dlKey) : "" }
    readonly property string ebookDlState: { revision; return downloads && ebookDlKey ? downloads.stateOf(ebookDlKey) : "" }
    readonly property var authorNames: Fmt.authors(book.author)
    readonly property string seriesLabel: Fmt.seriesName(book.series)
    signal play(string bookId)          // Listen
    signal read(string bookId)          // open the ebook in the reader
    signal readAlong(string bookId)     // play the audio and follow it in the reader
    signal showFiltered(string kind, string value)
    signal markFinished(string bookId, bool finished)   // wanted state: true = "Mark as finished"
    signal removeDownloadRequested(string key, string title)   // the host asks before deleting files

    MenuItem {
        visible: !menu.ebookOnly
        height: visible ? implicitHeight : 0
        text: qsTr("Listen")
        onTriggered: menu.play(menu.book.bookId)
    }
    MenuItem {
        visible: menu.ebookOnly || menu.hasEbook
        height: visible ? implicitHeight : 0
        text: qsTr("Read")
        onTriggered: menu.read(menu.book.bookId)
    }
    MenuItem {
        visible: menu.hasEbook && !menu.ebookOnly
        height: visible ? implicitHeight : 0
        text: qsTr("Read Along")
        onTriggered: menu.readAlong(menu.book.bookId)
    }
    MenuSeparator { visible: menu.canMark; height: visible ? implicitHeight : 0 }
    MenuItem {
        objectName: "markFinishedItem"
        visible: menu.canMark
        height: visible ? implicitHeight : 0
        text: menu.book.finished ? qsTr("Mark as not finished") : qsTr("Mark as finished")
        onTriggered: menu.markFinished(menu.book.bookId, !menu.book.finished)
    }
    MenuSeparator { visible: menu.downloads !== null; height: visible ? implicitHeight : 0 }
    // the item's main download: audio, or the ebook file for an ebook-only item
    MenuItem {
        visible: menu.downloads && menu.dlKey !== "" && (menu.dlState === "" || menu.dlState === "failed")
        height: visible ? implicitHeight : 0
        text: menu.dlState === "failed" ? qsTr("Retry Download") : qsTr("Download")
        onTriggered: menu.downloads.download(menu.dlKey)
    }
    MenuItem {
        visible: menu.downloads && menu.dlKey !== "" && (menu.dlState === "queued" || menu.dlState === "downloading")
        height: visible ? implicitHeight : 0
        text: qsTr("Cancel Download")
        onTriggered: menu.downloads.cancel(menu.dlKey)
    }
    MenuItem {
        visible: menu.downloads && menu.dlKey !== "" && menu.dlState === "done"
        height: visible ? implicitHeight : 0
        text: qsTr("Remove Download")
        onTriggered: menu.removeDownloadRequested(menu.dlKey, menu.book.title)
    }
    // the ebook of an audiobook, kept separately so reading works offline too
    MenuItem {
        visible: menu.downloads && menu.ebookDlKey !== "" && (menu.ebookDlState === "" || menu.ebookDlState === "failed")
        height: visible ? implicitHeight : 0
        text: menu.ebookDlState === "failed" ? qsTr("Retry Ebook Download") : qsTr("Download Ebook")
        onTriggered: menu.downloads.download(menu.ebookDlKey)
    }
    MenuItem {
        visible: menu.downloads && menu.ebookDlKey !== "" && (menu.ebookDlState === "queued" || menu.ebookDlState === "downloading")
        height: visible ? implicitHeight : 0
        text: qsTr("Cancel Ebook Download")
        onTriggered: menu.downloads.cancel(menu.ebookDlKey)
    }
    MenuItem {
        visible: menu.downloads && menu.ebookDlKey !== "" && menu.ebookDlState === "done"
        height: visible ? implicitHeight : 0
        text: qsTr("Remove Ebook Download")
        onTriggered: menu.removeDownloadRequested(menu.ebookDlKey, menu.book.title)
    }
    MenuSeparator {}
    MenuItem {
        visible: menu.authorNames.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Show Books by %1").arg(menu.authorNames[0])
        contentItem: Label {
            text: parent.text; font: parent.font; textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            color: parent.highlighted ? parent.palette.highlightedText : parent.palette.text   // server text: never rich text
            Accessible.ignored: true
        }
        onTriggered: menu.showFiltered("author", menu.authorNames[0])
    }
    MenuItem {
        visible: menu.seriesLabel.length > 0
        height: visible ? implicitHeight : 0
        text: qsTr("Show Series “%1”").arg(menu.seriesLabel)
        contentItem: Label {
            text: parent.text; font: parent.font; textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
            color: parent.highlighted ? parent.palette.highlightedText : parent.palette.text   // server text: never rich text
            Accessible.ignored: true
        }
        onTriggered: menu.showFiltered("series", menu.seriesLabel)
    }
}
