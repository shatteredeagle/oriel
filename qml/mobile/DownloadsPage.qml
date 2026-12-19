// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// Skeleton (M1): filled in by the next commits.
Rectangle {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    color: Theme.window
    function scrollToTop() {}
    TopBar { width: parent.width; title: qsTr("Downloads") }
}
