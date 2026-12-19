// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// STUB (M1): replaced by M3's real Now Playing sheet. Opened by MobileWindow.openNowPlaying() with the page properties.
BottomSheet {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    fullScreen: true
    title: qsTr("Now Playing")
    Label { anchors.centerIn: parent; text: root.player ? root.player.title : ""; color: Theme.secondaryText }
}
