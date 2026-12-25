// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt
import "Status.js" as St

// Downloads (android-design.md 4.6): summary line and storage bar (used by Oriel, free on the device), one row per
// download with its state, swipe left to remove (with undo) or the trash button, Retry on failures, Remove All with a
// confirmation, and a banner when downloads wait for Wi-Fi.
// Optional backend fields (shown only when present): downloads.freeBytes, downloads.deviceBytes, downloads.waitingForWifi.
Rectangle {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    color: Theme.window

    readonly property int count: downloads ? downloads.model.count - (pendingId.length && downloads.stateOf(pendingId).length ? 1 : 0) : 0
    readonly property bool hasDevice: downloads && downloads.deviceBytes !== undefined && downloads.deviceBytes > 0
    readonly property bool wifiWait: downloads && downloads.waitingForWifi === true
    readonly property alias list: list
    // A removal waits 8 s for Undo before it really deletes; a second removal commits the first at once.
    property string pendingId: ""
    readonly property alias pending: undoTimer

    function scrollToTop() { list.positionViewAtBeginning() }
    // The core's reason for a failed or backing-off row ("Not enough storage: ...", "Connection lost, retrying ..."); optional.
    function errorOf(row) {
        var m = downloads && downloads.model && downloads.model.get ? downloads.model.get(row) : null
        return m && m.error ? String(m.error) : ""
    }
    function detail(st, progress, size, err) {
        switch (st) {
        case "done": return qsTr("Downloaded · %1").arg(St.sizeText(size))
        case "downloading": return qsTr("Downloading · %1% of %2").arg(Math.round(progress * 100)).arg(St.sizeText(size))
        case "paused": return qsTr("Paused · %1% of %2").arg(Math.round(progress * 100)).arg(St.sizeText(size))
        case "queued":
            if (root.wifiWait) return qsTr("Waiting for Wi-Fi · %1").arg(St.sizeText(size))
            return err.length ? err : qsTr("Waiting · %1").arg(St.sizeText(size))
        case "failed": return err.length ? qsTr("Download failed: %1").arg(err) : qsTr("Download failed")
        }
        return ""
    }
    function commitPending() {
        undoTimer.stop()
        if (pendingId.length && downloads) downloads.remove(pendingId)
        pendingId = ""
    }
    function removeWithUndo(id, title) {
        commitPending()
        pendingId = id
        undoTimer.restart()
        win.showSnackbar(qsTr("Removed %1").arg(Fmt.cleanTitle(title)), qsTr("Undo"), function () {
            undoTimer.stop(); root.pendingId = ""
        })
    }
    Timer { id: undoTimer; interval: 8200; onTriggered: root.commitPending() }
    Component.onDestruction: if (pendingId.length && downloads) downloads.remove(pendingId)

    function confirmRemoveAll() {
        var s = win.openSheet(confirmC, {
            title: qsTr("Remove all downloads?"),
            message: qsTr("The books stay in your library and on the server. You can download them again later."),
            confirmText: qsTr("Remove All") })
        if (s) s.confirmed.connect(function () { root.commitPending(); root.downloads.removeAll() })
    }
    Component { id: confirmC; ConfirmSheet {} }

    TopBar {
        id: bar
        width: parent.width
        title: qsTr("Downloads")
        IconButton {
            visible: root.count > 0
            glyph: "trash"; tip: qsTr("Remove all downloads")
            onClicked: root.confirmRemoveAll()
        }
    }

    // ------------------------------------------------------------ banner, summary, storage bar
    Column {
        id: header
        anchors.top: bar.bottom
        width: parent.width
        visible: root.count > 0 || root.wifiWait

        Rectangle {
            visible: root.wifiWait
            width: parent.width
            height: visible ? bannerRow.implicitHeight + 16 : 0
            color: Qt.alpha(Theme.highlight, 0.14)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: qsTr("Downloads are waiting for Wi-Fi. They continue when you connect. Wi-Fi only is on in Settings.")
            RowLayout {
                id: bannerRow
                anchors.fill: parent
                anchors.margins: 8
                anchors.leftMargin: Theme.gutter
                spacing: 12
                Glyph { Layout.preferredWidth: 24; Layout.preferredHeight: 24; name: "wifi"; color: Theme.text }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("Waiting for Wi-Fi. Downloads continue when you connect. You can change this in Settings.")
                    Accessible.ignored: true
                }
                Button {
                    text: qsTr("Settings")
                    Layout.minimumHeight: Theme.touchMin
                    onClicked: root.win.selectTab(3)
                    Accessible.name: qsTr("Open download settings")
                }
            }
        }
        Item {
            visible: root.count > 0
            width: parent.width
            height: visible ? sumCol.implicitHeight + 24 : 0
            Column {
                id: sumCol
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: Theme.gutter; anchors.rightMargin: Theme.gutter
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Label {
                    textFormat: Text.PlainText
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("%1 · %2 on this device").arg(Fmt.plural(root.count, qsTr("book"), qsTr("books")))
                          .arg(root.downloads ? St.sizeText(root.downloads.totalBytes) : "")
                    color: Theme.text
                }
                // storage bar: Oriel, other apps, free. The legend carries the numbers, so colour is not the only signal.
                Rectangle {
                    id: storage
                    visible: root.hasDevice
                    width: parent.width; height: 8; radius: 4
                    color: Theme.separator
                    readonly property real total: root.hasDevice ? root.downloads.deviceBytes : 1
                    readonly property real oriel: root.downloads ? root.downloads.totalBytes : 0
                    readonly property real freeB: root.hasDevice ? root.downloads.freeBytes : 0
                    readonly property real others: Math.max(0, total - freeB - oriel)
                    Accessible.role: Accessible.ProgressBar
                    Accessible.name: qsTr("Storage: Oriel %1, free %2").arg(St.sizeText(oriel)).arg(St.sizeText(freeB))
                    Row {
                        anchors.fill: parent
                        clip: true
                        Rectangle { width: parent.width * storage.oriel / storage.total; height: parent.height; color: Theme.highlight }
                        Rectangle { width: parent.width * storage.others / storage.total; height: parent.height; color: Theme.secondaryText; opacity: 0.55 }
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    visible: root.hasDevice
                    width: parent.width
                    wrapMode: Text.Wrap
                    font.pointSize: Theme.smallPt
                    color: Theme.secondaryText
                    text: qsTr("Oriel %1 · Free %2").arg(St.sizeText(storage.oriel)).arg(St.sizeText(storage.freeB))
                    Accessible.ignored: true
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
        }
    }

    ListView {
        id: list
        anchors.top: header.visible ? header.bottom : bar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: root.count > 0
        clip: true
        model: root.downloads ? root.downloads.model : null
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Downloaded books")
        delegate: SwipeDelegate {
            id: row
            required property int index
            required property string bookId
            required property string title
            required property string author
            required property url coverUrl
            required property double sizeBytes
            required property double progress
            required property string status
            required property string itemId
            required property bool isEbook
            readonly property bool busy: status === "downloading" || status === "queued" || status === "paused"
            readonly property string err: { root.downloads.revision; return (status === "failed" || status === "queued") ? root.errorOf(index) : "" }
            width: list.width
            readonly property bool hidden: bookId === root.pendingId       // a removal waiting for Undo
            visible: !hidden
            height: hidden ? 0 : Math.max(status === "failed" && err.length > 40 ? 96 : 76, implicitContentHeight + 16)   // grows with the system font size
            leftPadding: Theme.gutter; rightPadding: 4; topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author).arg(root.detail(status, progress, sizeBytes, err)) + (isEbook ? qsTr(", ebook") : "")
            onClicked: root.win.openDownload({ bookId: bookId, itemId: itemId, isEbook: isEbook })
            swipe.onCompleted: { swipe.close(); root.removeWithUndo(bookId, title) }
            swipe.right: Rectangle {      // revealed while swiping left
                width: row.width; height: row.height
                color: Theme.error
                anchors.right: parent.right
                Label { textFormat: Text.PlainText; anchors.right: parent.right; anchors.rightMargin: 24; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Remove"); color: "white"; font.weight: Font.DemiBold }
            }
            background: Rectangle { color: row.down ? Theme.hover : Theme.window; Rectangle { anchors.bottom: parent.bottom; x: Theme.gutter; width: parent.width - x; height: 1; color: Theme.separator } }
            contentItem: RowLayout {
                spacing: 12
                CoverImage {
                    Layout.preferredWidth: 48; Layout.preferredHeight: 48
                    title: row.title; author: row.author; source: row.coverUrl
                    radius: 4
                    Accessible.ignored: true
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: Fmt.cleanTitle(row.title); elide: Text.ElideRight; color: Theme.text; font.weight: Font.DemiBold; Accessible.ignored: true }
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: Fmt.authors(row.author).join(", "); elide: Text.ElideRight; color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                    ThinProgress { visible: row.status === "downloading"; Layout.fillWidth: true; value: row.progress; thickness: 4; Accessible.name: qsTr("%1 percent downloaded").arg(Math.round(row.progress * 100)) }
                    RowLayout {
                        spacing: 6
                        Glyph { visible: row.isEbook; Layout.preferredWidth: 14; Layout.preferredHeight: 14; name: "ebook"; stroke: 2; color: Theme.secondaryText; Accessible.name: qsTr("Ebook") }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: root.detail(row.status, row.progress, row.sizeBytes, row.err)
                            wrapMode: row.status === "failed" ? Text.Wrap : Text.NoWrap
                            maximumLineCount: row.status === "failed" ? 3 : 1
                            elide: Text.ElideRight
                            color: row.status === "failed" ? Theme.error : Theme.secondaryText
                            font.pointSize: Theme.smallPt
                            Accessible.ignored: true
                        }
                    }
                }
                Button {
                    visible: row.status === "paused"
                    text: qsTr("Resume")
                    Layout.preferredHeight: Theme.touchMin
                    onClicked: root.downloads.resume ? root.downloads.resume(row.bookId) : root.downloads.download(row.bookId)
                    Accessible.name: qsTr("Resume download of %1").arg(Fmt.cleanTitle(row.title))
                }
                Button {
                    visible: row.status === "failed"
                    text: qsTr("Retry")
                    Layout.preferredHeight: Theme.touchMin
                    onClicked: root.downloads.download(row.bookId)
                    Accessible.name: qsTr("Retry download of %1").arg(Fmt.cleanTitle(row.title))
                }
                IconButton {
                    glyph: row.busy ? "close" : "trash"
                    tip: row.busy ? qsTr("Cancel download of %1").arg(Fmt.cleanTitle(row.title))
                                  : qsTr("Remove download of %1").arg(Fmt.cleanTitle(row.title))
                    onClicked: row.busy ? root.downloads.cancel(row.bookId) : root.removeWithUndo(row.bookId, row.title)
                }
            }
        }
    }

    EmptyState {
        anchors.top: header.visible ? header.bottom : bar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        visible: root.count === 0
        heading: root.downloads ? qsTr("No downloaded books") : qsTr("Downloads are not available yet")
        body: root.downloads
              ? qsTr("Downloaded books play without a connection and keep your place in sync when you are back online. Open a book and choose Download.")
              : qsTr("This version cannot store books on this device yet. Everything plays by streaming from your server.")
        actionText: root.downloads ? qsTr("Browse Library") : ""
        onAction: root.win.selectTab(1)
    }
}
