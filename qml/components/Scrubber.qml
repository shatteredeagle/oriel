// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// elapsed | slider | remaining, for the whole book.
RowLayout {
    id: root
    property QtObject player
    property int skipBack: 30
    property int skipForward: 30
    spacing: 10
    readonly property real shown: slider.pressed ? slider.value : (player ? player.positionSec : 0)

    Label {
        text: Fmt.clock(root.shown)
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        font.features: { "tnum": 1 }
        Layout.minimumWidth: metrics.advanceWidth("00:00:00")
        horizontalAlignment: Text.AlignRight
        Accessible.ignored: true
    }
    Slider {
        id: slider
        Layout.fillWidth: true
        from: 0
        to: root.player && root.player.durationSec > 0 ? root.player.durationSec : 1
        value: root.player ? root.player.positionSec : 0
        enabled: root.player && root.player.hasBook
        stepSize: 30
        focusPolicy: Qt.StrongFocus
        Accessible.name: qsTr("Playback position")
        Accessible.description: qsTr("%1 of %2").arg(Fmt.clock(root.shown)).arg(Fmt.clock(to))
        onPressedChanged: if (!pressed) root.player.seek(value)
        Keys.onLeftPressed: root.player.skip(-root.skipBack)
        Keys.onRightPressed: root.player.skip(root.skipForward)
    }
    Label {
        text: "-" + Fmt.clock(Math.max(0, (root.player ? root.player.durationSec : 0) - root.shown))
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        font.features: { "tnum": 1 }
        Layout.minimumWidth: metrics.advanceWidth("-00:00:00")
        Accessible.ignored: true
    }
    FontMetrics { id: metrics; font.pointSize: Theme.smallPt }
}
