// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// Books stored on this device, and the ones on their way.
// Backend: the contract-request `downloads` object (model + download / cancel /
// remove / removeAll, see docs/contract-requests.md). Null: honest placeholder.
Rectangle {
    id: root
    property QtObject downloads
    property string playingId: ""
    readonly property int count: downloads ? downloads.model.count : 0
    signal openBook(string bookId)
    signal readBook(string itemId)      // a downloaded ebook: open it in the reader
    signal browse()
    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Downloads")

    function open(row) { if (row.isEbook) root.readBook(row.itemId); else root.openBook(row.bookId) }
    function sizeText(bytes) {
        if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + " GB"
        return Math.max(1, Math.round(bytes / 1048576)) + " MB"
    }
    // R2-19: removing a finished download deletes files and cannot be undone here, so it asks first (the phone has an Undo
    // snackbar instead). Cancelling a transfer that is still running changes nothing on disk worth keeping: no question.
    readonly property alias removeDialog: removeConfirm
    property string removeId: ""
    property string removeTitle: ""
    function askRemove(bookId, title, st) {
        if (st === "downloading" || st === "queued") { if (downloads) downloads.remove(bookId); return }
        removeId = bookId; removeTitle = Fmt.cleanTitle(title)
        removeConfirm.open()
    }
    function detail(st, progress, size, err) {
        switch (st) {
        case "done": return qsTr("Downloaded · %1").arg(sizeText(size))
        case "downloading": return qsTr("Downloading · %1% of %2").arg(Math.round(progress * 100)).arg(sizeText(size))
        case "queued": return err ? err : qsTr("Waiting · %1").arg(sizeText(size))
        case "failed": return err ? qsTr("Download failed: %1").arg(err) : qsTr("Download failed")
        }
        return ""
    }

    // summary line and Remove All
    Item {
        id: summary
        visible: root.count > 0
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        height: 44
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16; anchors.rightMargin: 16
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("%1 · %2 on this device").arg(Fmt.plural(root.count, qsTr("book"), qsTr("books"))).arg(root.downloads ? root.sizeText(root.downloads.totalBytes) : "")
                color: Theme.secondaryText
            }
            Button {
                text: qsTr("Remove All…")
                onClicked: confirm.open()
                Accessible.name: qsTr("Remove all downloads")
            }
        }
        Rectangle { anchors.bottom: parent.bottom; anchors.left: parent.left; anchors.right: parent.right; height: 1; color: Theme.separator }
    }
    Dialog {
        id: confirm
        anchors.centerIn: parent
        modal: true
        title: qsTr("Remove all downloads?")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: root.downloads.removeAll()
        Label {
            textFormat: Text.PlainText
            width: 320
            wrapMode: Text.Wrap
            text: qsTr("The books stay in your library and on the server. You can download them again later.")
        }
    }

    Dialog {
        id: removeConfirm
        objectName: "removeOneConfirm"
        contentWidth: 320          // fixed: the wrapped label inside made implicitWidth depend on itself (binding loop)
        anchors.centerIn: parent
        modal: true
        width: 400
        title: qsTr("Remove this download?")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: if (root.downloads) root.downloads.remove(root.removeId)
        Label {
            width: 320
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: qsTr("%1 will be deleted from this device. It stays in your library and on the server; you can download it again later.").arg(root.removeTitle)
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        anchors.topMargin: summary.visible ? summary.height : 0
        visible: root.count > 0
        clip: true
        model: root.downloads ? root.downloads.model : null
        keyNavigationEnabled: true
        activeFocusOnTab: true
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onReturnPressed: if (currentItem) root.open(currentItem)
        Keys.onDeletePressed: if (currentItem) root.askRemove(currentItem.bookId, currentItem.title, currentItem.status)
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Downloaded books")
        delegate: ItemDelegate {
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
            readonly property bool busy: status === "downloading" || status === "queued"
            // the core's reason for a failed or backing-off row ("Not enough storage: ...", "Connection lost, retrying ...") (R3U-27)
            readonly property string err: {
                if (root.downloads) root.downloads.revision
                var m = status === "failed" || status === "queued" ? (root.downloads && root.downloads.model && root.downloads.model.get ? root.downloads.model.get(index) : null) : null
                return m && m.error ? String(m.error) : ""
            }
            readonly property bool sel: ListView.isCurrentItem && list.activeFocus
            width: list.width
            height: 64
            leftPadding: 16; rightPadding: 12
            topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author).arg(root.detail(status, progress, sizeBytes, err)) + (isEbook ? qsTr(", ebook") : "")
            onClicked: { list.currentIndex = index; list.forceActiveFocus() }
            onDoubleClicked: if (status === "done") root.open(row)
            background: Rectangle {
                color: row.sel ? Theme.highlight : (row.index % 2 ? Theme.alternateBase : Theme.base)
                Rectangle { visible: row.hovered && !row.sel; anchors.fill: parent; color: Theme.hover }
            }
            contentItem: RowLayout {
                spacing: 12
                readonly property color fg: row.sel ? Theme.highlightedText : Theme.text
                readonly property color fg2: row.sel ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                CoverImage {
                    Layout.preferredWidth: 44; Layout.preferredHeight: 44
                    title: row.title; author: row.author; source: row.coverUrl
                    radius: 2
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: Fmt.cleanTitle(row.title); elide: Text.ElideRight; color: parent.parent.parent.fg }
                        Glyph {
                            visible: row.isEbook
                            Layout.preferredWidth: 14; Layout.preferredHeight: 14
                            name: "ebook"; stroke: 2; color: parent.parent.parent.fg2
                            Accessible.name: qsTr("Ebook")
                        }
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: Fmt.authors(row.author).join(", ")
                        elide: Text.ElideRight; color: parent.parent.fg2; font.pointSize: Theme.smallPt
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8
                        ThinProgress {
                            visible: row.status === "downloading"
                            Layout.preferredWidth: 140
                            value: row.progress
                            Accessible.name: qsTr("%1 percent downloaded").arg(Math.round(row.progress * 100))
                        }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: root.detail(row.status, row.progress, row.sizeBytes, row.err)
                            elide: Text.ElideRight
                            color: row.status === "failed" && !row.sel ? Theme.error : parent.parent.parent.fg2
                            font.pointSize: Theme.smallPt
                            font.features: { "tnum": 1 }
                        }
                    }
                }
                Button {
                    visible: row.status === "failed"
                    text: qsTr("Retry")
                    onClicked: root.downloads.download(row.bookId)
                    Accessible.name: qsTr("Retry download of %1").arg(Fmt.cleanTitle(row.title))
                }
                GlyphButton {
                    glyph: row.busy ? "close" : "trash"; glyphSize: 18
                    tip: row.busy ? qsTr("Cancel download of %1").arg(Fmt.cleanTitle(row.title))
                                  : qsTr("Remove download of %1").arg(Fmt.cleanTitle(row.title))
                    onClicked: root.askRemove(row.bookId, row.title, row.status)
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        visible: root.count === 0
        heading: root.downloads ? qsTr("No downloaded books") : qsTr("Downloads are not available yet")
        body: root.downloads
              ? qsTr("Downloaded books play without a connection and keep your place in sync when you are back online. Right-click a book and choose Download.")
              : qsTr("This version cannot store books on this device yet. Everything plays by streaming from your server.")
        actionText: root.downloads ? qsTr("Browse Library") : ""
        onAction: root.browse()
    }
}
