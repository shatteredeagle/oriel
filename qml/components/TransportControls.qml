// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Skip back 30 / play-pause / skip forward 30.
RowLayout {
    id: root
    property QtObject player
    property int skipBack: 30
    property int skipForward: 30
    spacing: 4

    GlyphButton {
        glyph: "back"; glyphSize: 24; badge: String(root.skipBack)
        tip: qsTr("Skip back %1 seconds (J)").arg(root.skipBack)
        onClicked: root.player.skip(-root.skipBack)
    }
    RoundButton {
        id: play
        implicitWidth: 42; implicitHeight: 42
        hoverEnabled: true
        focusPolicy: Qt.StrongFocus
        enabled: root.player && root.player.hasBook
        Accessible.name: root.player && root.player.playing ? qsTr("Pause") : qsTr("Play")
        ToolTip.visible: hovered
        ToolTip.delay: 600
        ToolTip.text: Accessible.name + qsTr(" (Space)")
        onClicked: root.player.togglePlay()
        contentItem: Glyph {
            name: root.player && root.player.playing ? "pause" : "play"
            color: play.palette.buttonText
            implicitWidth: 22; implicitHeight: 22
            // optical centring: a triangle looks left-heavy without a nudge
            anchors.horizontalCenterOffset: root.player && root.player.playing ? 0 : 1
        }
    }
    GlyphButton {
        glyph: "fwd"; glyphSize: 24; badge: String(root.skipForward)
        tip: qsTr("Skip forward %1 seconds (K)").arg(root.skipForward)
        onClicked: root.player.skip(root.skipForward)
    }
}
