// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// What the player is doing when nothing else shows it (R3U-1): a book that is loading, a stream that stalled, a load or an output
// that failed. Reads `error`, `loading` and `buffering` of the player; shows nothing while all three are quiet. Shared by both shells:
// the desktop puts it above the transport bar, the phone floats it above the sheets.
//
// Dismiss hides the error until the player reports another one; Try again (when the shell knows which book was asked for) emits
// retryRequested().
Rectangle {
    id: root
    objectName: "playbackStatus"
    property QtObject player
    property bool touch: false
    property bool canRetry: false
    property int bufferingDelayMs: 700          // a stream that stalls for a blink is not worth a banner
    signal retryRequested()

    property bool dismissed: false
    property bool _stalled: false
    readonly property string errorText: player && player.error !== undefined && player.error ? String(player.error) : ""
    readonly property bool failed: errorText.length > 0 && !dismissed
    readonly property bool loading: !failed && !!player && player.loading === true
    readonly property bool buffering: !failed && !loading && _stalled
    readonly property string statusText: failed ? qsTr("Can’t play this book. %1").arg(errorText)
        : loading ? qsTr("Loading the book…")
        : buffering ? qsTr("Buffering…") : ""

    visible: failed || loading || buffering
    implicitHeight: row.implicitHeight + 16
    radius: 8
    color: Theme.base
    border.width: 1
    border.color: failed ? Theme.error : Theme.separator
    Accessible.role: failed ? Accessible.AlertMessage : Accessible.StaticText
    Accessible.name: statusText

    Connections {
        target: root.player
        ignoreUnknownSignals: true
        function onErrorChanged() { root.dismissed = false }
        function onBufferingChanged() { root._syncStall() }
        function onPlayingChanged() { root._syncStall() }
        function onHasBookChanged() { root._syncStall() }
    }
    function _syncStall() {
        var s = !!player && player.buffering === true && player.playing === true && player.hasBook === true
        if (!s) { stallTimer.stop(); _stalled = false } else if (!_stalled) stallTimer.restart()
    }
    Component.onCompleted: _syncStall()
    Timer { id: stallTimer; interval: root.bufferingDelayMs; onTriggered: root._stalled = true }

    RowLayout {
        id: row
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 8 }
        spacing: 8
        BusyIndicator {
            visible: !root.failed
            running: visible
            implicitWidth: 22; implicitHeight: 22
            Accessible.ignored: true
        }
        Label {
            objectName: "playbackStatusText"
            Layout.fillWidth: true
            text: root.statusText
            textFormat: Text.PlainText          // the message can carry a server's words
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: root.failed ? Theme.error : Theme.text
            Accessible.ignored: true
        }
        Button {
            objectName: "playbackStatusRetry"
            visible: root.failed && root.canRetry
            Layout.minimumHeight: root.touch ? 48 : 0
            text: qsTr("Try again")
            flat: true
            onClicked: root.retryRequested()
        }
        Button {
            objectName: "playbackStatusDismiss"
            visible: root.failed
            Layout.minimumHeight: root.touch ? 48 : 0
            text: qsTr("Dismiss")
            flat: true
            onClicked: root.dismissed = true
        }
    }
}
