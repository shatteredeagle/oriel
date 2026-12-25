// SPDX-License-Identifier: MIT
import QtQuick

// Notification permission (Android 13+), asked when it matters: at the first Play or the first download, after one
// line of explanation, not at the first launch before sign-in (review U6). The system dialog only follows the user's
// "Allow" here; "Not now" is remembered (asked once per install) and playback works without the permission.
// `platform` is PlatformServices; without it (desktop, mock mode) or off Android, nothing happens.
QtObject {
    id: root
    property QtObject host
    property QtObject platform
    property QtObject player
    property QtObject downloads

    property bool _shown: false

    function _maybeAsk() {
        if (_shown || !platform || !host || typeof platform.needsNotificationPermission !== "function") return
        if (!platform.needsNotificationPermission()) return
        _shown = true
        var s = host.openSheet(sheetC, {
            title: qsTr("Show playback and download progress?"),
            message: qsTr("Oriel needs to show a notification while it plays or downloads, so you can pause from the lock screen and see progress."),
            confirmText: qsTr("Continue"),
            cancelText: qsTr("Not now") })
        if (!s) { _shown = false; return }
        var allowed = false
        s.confirmed.connect(function () { allowed = true; platform.answerNotificationPrompt(true) })
        s.closed.connect(function () { if (!allowed) platform.answerNotificationPrompt(false) })
    }

    property Component sheetC: ConfirmSheet {}

    // Playback that started from the car, a headset button or the lock screen never raised playingChanged in this UI: when
    // the UI opens (or comes back to the front) while a book is already playing, ask once then (R2-18).
    Component.onCompleted: Qt.callLater(function () { if (root.player && root.player.playing) root._maybeAsk() })
    property Connections _a: Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && root.player && root.player.playing) root._maybeAsk() }
    }

    property Connections _p: Connections {
        target: root.player
        ignoreUnknownSignals: true
        function onPlayingChanged() { if (root.player && root.player.playing) root._maybeAsk() }
    }
    property Connections _d: Connections {
        target: root.downloads
        ignoreUnknownSignals: true
        function onActiveCountChanged() { if (root.downloads && root.downloads.activeCount > 0) root._maybeAsk() }
    }
}
