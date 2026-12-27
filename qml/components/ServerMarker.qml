// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "Fmt.js" as Fmt

// "The server is here" on the progress bar (docs/sync.md, the server marker): a small amber flag on the track at the position the
// server holds when that is 30 s or more from this device's (PlayerController::serverPositionSec; -1 hides it). Click / tap /
// Space jumps there with a normal seek, so the jump is reported and "Jumped from ..., Undo" is offered. Put it inside the slider
// with `trackLeft`/`trackSpan` set to the span the thumb centre travels; `lo`/`hi` are the scale's seconds. Outside the scale
// (a chapter scale on the phone) it sits on the near edge.
AbstractButton {
    id: root
    property QtObject player
    property real lo: 0
    property real hi: 1
    property real trackLeft: 0
    property real trackSpan: 0
    property bool touch: Theme.isMobile === true

    readonly property real sec: player && player.serverPositionSec !== undefined ? player.serverPositionSec : -1
    readonly property string device: player && player.serverDevice ? player.serverDevice : ""
    readonly property real fraction: hi > lo ? Math.max(0, Math.min(1, (sec - lo) / (hi - lo))) : 0
    readonly property string label: device.length > 0 ? qsTr("Server is at %1 (%2)").arg(Fmt.clock(sec)).arg(device) : qsTr("Server is at %1").arg(Fmt.clock(sec))

    visible: Theme.showServerMarker && !!player && !!player.hasBook && sec >= 0   // Settings > "Show where the server is": off = not drawn, not focusable, not announced
    z: 20                                       // above the slider's seek guard, which swallows presses away from the thumb
    width: touch ? 36 : 22
    height: parent ? parent.height : 24
    x: trackLeft + fraction * trackSpan - width / 2
    focusPolicy: Qt.StrongFocus
    hoverEnabled: !touch
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("%1. Tap to jump there").arg(label)
    ToolTip.visible: hovered && !touch
    ToolTip.delay: 400
    ToolTip.text: qsTr("%1. Click to jump there").arg(label)
    onClicked: if (player) player.seek(sec)

    contentItem: Item {}
    background: Item {
        // a flag: a thin pole over the track and a pennant at its head
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: 2; height: root.touch ? 22 : 16
            radius: 1
            color: Theme.serverMarker
        }
        Rectangle {
            id: pennant
            x: parent.width / 2 + 1
            y: (parent.height - (root.touch ? 22 : 16)) / 2
            width: root.touch ? 11 : 8; height: width
            color: Theme.serverMarker
            radius: 1
        }
        Rectangle {          // keyboard focus and hover
            anchors.centerIn: parent
            width: parent.width - 2; height: root.touch ? 30 : 22
            radius: 4
            color: "transparent"
            border.width: root.visualFocus ? 2 : 0
            border.color: Theme.highlight
            Rectangle { anchors.fill: parent; radius: 4; color: Theme.serverMarker; opacity: root.hovered || root.down ? 0.16 : 0 }
        }
    }
}
