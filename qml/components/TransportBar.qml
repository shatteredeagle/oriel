// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Bottom transport bar. Switches to a three-row layout when narrow.
Rectangle {
    id: root
    property QtObject player
    property QtObject continuity: null
    property QtObject reader
    property int skipBack: 30
    property int skipForward: 30
    property int sleepDefault: 30
    property var rates: [0.75, 1.0, 1.25, 1.5, 1.75, 2.0]
    readonly property bool compact: width < 760
    signal openNowPlaying()
    signal readRequested()
    // The layout in use shows one of the two TransportExtras; the volume popup belongs to it.
    readonly property var extras: compact ? narrowExtras : wideExtras
    function openVolume() { extras.volumePopup.open() }
    function closeVolume() { wideExtras.volumePopup.close(); narrowExtras.volumePopup.close() }
    color: Theme.window
    implicitHeight: compact ? narrow.implicitHeight + 16 : wide.implicitHeight + 20
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Playback controls")

    Rectangle { width: parent.width; height: 1; color: Theme.separator }

    RowLayout {
        id: wide
        visible: !root.compact
        anchors.fill: parent
        anchors.leftMargin: 14; anchors.rightMargin: 10
        anchors.topMargin: 10; anchors.bottomMargin: 10
        spacing: 16
        TransportInfo {
            Layout.preferredWidth: Math.min(320, root.width * 0.28)
            Layout.minimumWidth: 200
            player: root.player
            onActivated: root.openNowPlaying()
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            TransportControls { Layout.alignment: Qt.AlignHCenter; player: root.player; continuity: root.continuity; skipBack: root.skipBack; skipForward: root.skipForward }
            Scrubber { Layout.fillWidth: true; Layout.maximumWidth: 720; Layout.alignment: Qt.AlignHCenter; player: root.player; skipBack: root.skipBack; skipForward: root.skipForward }
        }
        TransportExtras { id: wideExtras; Layout.preferredWidth: implicitWidth; player: root.player; reader: root.reader; onReadRequested: root.readRequested(); sleepDefault: root.sleepDefault; rates: root.rates }
    }

    ColumnLayout {
        id: narrow
        visible: root.compact
        anchors.fill: parent
        anchors.leftMargin: 12; anchors.rightMargin: 8
        anchors.topMargin: 8; anchors.bottomMargin: 6
        spacing: 8
        TransportInfo {
            Layout.fillWidth: true
            coverSize: 44
            player: root.player
            onActivated: root.openNowPlaying()
        }
        Scrubber { Layout.fillWidth: true; player: root.player; skipBack: root.skipBack; skipForward: root.skipForward }
        RowLayout {
            Layout.fillWidth: true
            TransportControls { player: root.player; continuity: root.continuity; skipBack: root.skipBack; skipForward: root.skipForward }
            Item { Layout.fillWidth: true }
            TransportExtras { id: narrowExtras; player: root.player; reader: root.reader; onReadRequested: root.readRequested(); sleepDefault: root.sleepDefault; rates: root.rates }
        }
    }
}
