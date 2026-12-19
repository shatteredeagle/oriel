// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// STUB (M1): replaced by M2's real title page. Pushed by MobileWindow.openBook(bookId).
Rectangle {
    id: root
    required property string bookId
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    color: Theme.window
    TopBar { width: parent.width; title: qsTr("Book"); showBack: true; onBackClicked: root.win.handleBack() }
    Label { anchors.centerIn: parent; text: root.bookId; color: Theme.secondaryText }
}
