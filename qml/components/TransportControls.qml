// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Skip back 30 / play-pause / skip forward 30.
// Phone: `touch` (48 dp targets, pressed feedback, no tooltips), `chapterButtons` adds
// previous / next chapter at both ends, `playSize` sets the play button (72 on Now Playing).
RowLayout {
    id: root
    property QtObject player
    property QtObject continuity: null        // Continuity.qml: Play on a paused book may first move to where the ebook was left (docs/sync.md)
    property int skipBack: 30
    property int skipForward: 30
    property bool touch: Theme.isMobile === true
    property bool chapterButtons: false
    property real playSize: touch ? 56 : 42
    spacing: touch ? 8 : 4
    // A book that is loading, or a Play that is still working out where to start (Continuity): the play button spins (R3U-1)
    readonly property bool busy: (!!player && player.loading === true) || (!!continuity && continuity.pending === true)

    GlyphButton {
        visible: root.chapterButtons
        touch: root.touch
        glyph: "prevch"; glyphSize: 22
        tip: qsTr("Previous chapter")
        enabled: root.player && root.player.hasBook
        onClicked: root.player.prevChapter()
    }
    GlyphButton {
        touch: root.touch
        glyph: "back"; glyphSize: root.touch ? 30 : 24; badge: String(root.skipBack)
        tip: root.touch ? qsTr("Skip back %1 seconds").arg(root.skipBack) : qsTr("Skip back %1 seconds (J)").arg(root.skipBack)
        onClicked: root.player.skip(-root.skipBack)
    }
    RoundButton {
        id: play
        objectName: "play"
        implicitWidth: root.playSize; implicitHeight: root.playSize
        hoverEnabled: !root.touch
        focusPolicy: Qt.StrongFocus
        enabled: root.player && root.player.hasBook
        Accessible.name: root.busy ? qsTr("Loading") : root.player && root.player.playing ? qsTr("Pause") : qsTr("Play")
        ToolTip.visible: hovered && !root.touch
        ToolTip.delay: 600
        ToolTip.text: Accessible.name + qsTr(" (Space)")
        onClicked: root.continuity ? root.continuity.togglePlay() : root.player.togglePlay()
        contentItem: Item {
            implicitWidth: root.touch ? root.playSize * 0.45 : 22
            implicitHeight: implicitWidth
            Glyph {
                objectName: "playGlyph"
                anchors.centerIn: parent
                width: parent.implicitWidth; height: width
                visible: !root.busy
                name: root.player && root.player.playing ? "pause" : "play"
                color: play.palette.buttonText
                // optical centring: a triangle looks left-heavy without a nudge
                anchors.horizontalCenterOffset: root.player && root.player.playing ? 0 : 1
            }
            BusyIndicator {
                objectName: "playBusy"
                anchors.centerIn: parent
                width: parent.implicitWidth + 6; height: width
                visible: root.busy
                running: visible
                palette.dark: play.palette.buttonText
                Accessible.ignored: true
            }
        }
    }
    GlyphButton {
        touch: root.touch
        glyph: "fwd"; glyphSize: root.touch ? 30 : 24; badge: String(root.skipForward)
        tip: root.touch ? qsTr("Skip forward %1 seconds").arg(root.skipForward) : qsTr("Skip forward %1 seconds (K)").arg(root.skipForward)
        onClicked: root.player.skip(root.skipForward)
    }
    GlyphButton {
        visible: root.chapterButtons
        touch: root.touch
        glyph: "nextch"; glyphSize: 22
        tip: qsTr("Next chapter")
        enabled: root.player && root.player.hasBook
        onClicked: root.player.nextChapter()
    }
}
