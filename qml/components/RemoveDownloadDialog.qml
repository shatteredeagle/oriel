// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "Fmt.js" as Fmt

// "Remove this download?" for the desktop paths that delete a finished download (library menu, Now Playing). The Downloads page has its own
// copy of this question. ask(key, title) opens it; OK removes the files.
Dialog {
    id: root
    property QtObject downloads
    property string key: ""
    property string bookTitle: ""
    function ask(k, title) { key = k; bookTitle = Fmt.cleanTitle(title || ""); open() }
    objectName: "removeDownloadDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: 400
    title: qsTr("Remove this download?")
    standardButtons: Dialog.Cancel | Dialog.Ok
    onAccepted: if (downloads && key.length) downloads.remove(key)
    Label {
        width: 320
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        text: bookTitle.length ? qsTr("%1 will be deleted from this device. It stays in your library and on the server; you can download it again later.").arg(bookTitle)
                               : qsTr("It will be deleted from this device. It stays in your library and on the server; you can download it again later.")
    }
}
