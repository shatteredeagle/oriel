// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// Long-press sheet for one title, with the entries of the desktop context menu (components/BookMenu.qml):
// Listen, Read, Read Along, Download / Cancel / Remove, Download Ebook, Show Author, Show Series.
// What the backend cannot do is left out exactly as BookMenu does: no `downloads` object, no download
// entries; no ebook, no Read; an ebook-only title has no Listen and no Read Along.
// Hosted by MobileWindow.openSheet(); every entry closes the sheet.
Item {
    id: root
    property var win
    property QtObject library
    property QtObject player
    property QtObject downloads
    property QtObject reader
    property string bookId
    property string title
    property string author
    property string series
    BookKit { id: kit; library: root.library; player: root.player; downloads: root.downloads; reader: root.reader; win: root.win }
    signal closeRequested()

    readonly property bool ebookOnly: kit.ebookOnlyBook(bookId)
    readonly property bool hasEbook: kit.hasEbookBook(bookId)
    readonly property string ebookItem: kit.ebookItemOf(bookId)
    readonly property string dlKey: ebookOnly ? kit.ebookKey(ebookItem) : bookId
    readonly property string ebookDlKey: hasEbook && !ebookOnly ? kit.ebookKey(ebookItem) : ""
    readonly property int revision: downloads && downloads.revision !== undefined ? downloads.revision : 0
    readonly property string dlState: { revision; return downloads && dlKey ? downloads.stateOf(dlKey) : "" }
    readonly property string ebookDlState: { revision; return downloads && ebookDlKey ? downloads.stateOf(ebookDlKey) : "" }
    readonly property var authorNames: Fmt.authors(author)
    readonly property string seriesLabel: Fmt.seriesName(series)

    // [{ key, text, glyph, group }] in display order; `group` changes draw a separator. Tests read this.
    readonly property var entries: {
        var e = []
        if (!ebookOnly) e.push({ key: "listen", text: qsTr("Listen"), glyph: "headphones", group: 0 })
        if (ebookOnly || hasEbook) e.push({ key: "read", text: qsTr("Read"), glyph: "ebook", group: 0 })
        if (hasEbook && !ebookOnly) e.push({ key: "readAlong", text: qsTr("Read Along"), glyph: "readalong", group: 0 })
        if (kit.canMark) e.push({ key: "markFinished", text: kit.markLabel(kit.isFinished(bookId)), glyph: "check", group: 0 })
        if (downloads && dlKey !== "") {
            if (dlState === "" || dlState === "failed")
                e.push({ key: "download", text: dlState === "failed" ? qsTr("Retry Download") : qsTr("Download"), glyph: "download", group: 1 })
            else if (dlState === "queued" || dlState === "downloading")
                e.push({ key: "cancel", text: qsTr("Cancel Download"), glyph: "close", group: 1 })
            else if (dlState === "done")
                e.push({ key: "remove", text: qsTr("Remove Download"), glyph: "trash", group: 1 })
        }
        if (downloads && ebookDlKey !== "") {
            if (ebookDlState === "" || ebookDlState === "failed")
                e.push({ key: "ebookDownload", text: ebookDlState === "failed" ? qsTr("Retry Ebook Download") : qsTr("Download Ebook"), glyph: "download", group: 1 })
            else if (ebookDlState === "queued" || ebookDlState === "downloading")
                e.push({ key: "ebookCancel", text: qsTr("Cancel Ebook Download"), glyph: "close", group: 1 })
            else if (ebookDlState === "done")
                e.push({ key: "ebookRemove", text: qsTr("Remove Ebook Download"), glyph: "trash", group: 1 })
        }
        if (authorNames.length > 0) e.push({ key: "author", text: qsTr("Show Books by %1").arg(authorNames[0]), glyph: "search", group: 2 })
        if (seriesLabel.length > 0) e.push({ key: "series", text: qsTr("Show Series “%1”").arg(seriesLabel), glyph: "list", group: 2 })
        return e
    }

    // the sheet is gone by now: one line says what happens next, and why a download waits (R3U-27)
    function sayDownloading(k, ttl, dls) {
        if (k && k.win && typeof k.win.showSnackbar === "function")
            k.win.showSnackbar(dls && dls.waitingForWifi === true ? qsTr("Waiting for Wi-Fi: “%1” downloads when you are on Wi-Fi").arg(Fmt.cleanTitle(ttl))
                                                                 : qsTr("Downloading “%1”").arg(Fmt.cleanTitle(ttl)), "", null)
    }
    function trigger(key) {
        // close first: the host may tear this sheet down, and the action only needs what is captured here
        var id = bookId, ttl = title, author = authorNames[0], series = seriesLabel, dk = dlKey, ek = ebookDlKey, dls = downloads, k = kit
        closeRequested()
        k.closeSheet()
        switch (key) {
        case "listen": k.listen(id); break
        case "read": k.read(id); break
        case "readAlong": k.readAlong(id); break
        case "markFinished": k.toggleFinished(id, ttl); break
        case "download": dls.download(dk); sayDownloading(k, ttl, dls); break
        case "cancel": dls.cancel(dk); break
        case "remove": k.confirmRemoveDownload(dls, dk, ttl); break
        case "ebookDownload": dls.download(ek); sayDownloading(k, ttl, dls); break
        case "ebookCancel": dls.cancel(ek); break
        case "ebookRemove": k.confirmRemoveDownload(dls, ek, ttl); break
        case "author": k.showFiltered("author", author); break
        case "series": k.showFiltered("series", series); break
        }
    }

    implicitHeight: col.implicitHeight
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Actions for %1").arg(Fmt.cleanTitle(title))

    ColumnLayout {
        id: col
        width: parent.width
        spacing: 0
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 16; Layout.rightMargin: 16; Layout.topMargin: 8; Layout.bottomMargin: 4
            text: Fmt.cleanTitle(root.title)
            font.weight: Font.DemiBold
            elide: Text.ElideRight
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: 16; Layout.rightMargin: 16; Layout.bottomMargin: 6
            visible: text.length > 0
            text: root.authorNames.join(", ")
            elide: Text.ElideRight
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
        Repeater {
            model: root.entries
            ColumnLayout {
                id: item
                required property int index
                required property var modelData
                Layout.fillWidth: true
                spacing: 0
                Rectangle {
                    visible: item.index > 0 && root.entries[item.index - 1].group !== item.modelData.group
                    Layout.fillWidth: true; height: 1; color: Theme.separator
                }
                SheetRow {
                    objectName: "bookEntry-" + item.modelData.key
                    Layout.fillWidth: true
                    text: item.modelData.text
                    glyph: item.modelData.glyph
                    onClicked: root.trigger(item.modelData.key)
                }
            }
        }
        Item { Layout.preferredHeight: 8 }
    }
}
