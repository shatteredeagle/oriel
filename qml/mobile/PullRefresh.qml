// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

// Pull-to-refresh for a Flickable: declare it as a child of the Flickable (it then rides in the content, above the top edge).
// Pulling down past 80 px and letting go emits requested(). A touch gesture only: every screen that uses it also has a
// button (Home's top bar, Settings, Sync now) for TalkBack, switch access and the keyboard, and the notice says the result.
Item {
    id: root
    required property Flickable flick
    property bool busy: false
    property bool active: true                  // false: no pulling here (the indicator stays hidden)
    signal requested()

    y: -height - 4
    width: flick.width
    height: 40
    visible: (active && flick.contentY < -flick.topMargin - 4) || busy
    opacity: busy ? 1 : Math.max(0, Math.min(1, (-flick.contentY - flick.topMargin) / 80))
    BusyIndicator { anchors.centerIn: parent; width: 32; height: 32; running: root.visible; Accessible.ignored: true }
    Accessible.ignored: true
    Connections {
        target: root.flick
        function onDragEnded() { if (root.flick.contentY < -80 && !root.busy && root.active) root.requested() }
    }
}
