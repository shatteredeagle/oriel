// SPDX-License-Identifier: MIT
import QtQuick

// "Jumped from 1:02:10, Undo": after any explicit seek of more than `minJumpSec`, the window's notice offers to go back.
// A big jump is the one that costs the listener their place (a stray click on the progress bar, a wrong chapter), and a
// book that was only seeked with the skip buttons (at most a minute) stays out of the way.
//
// The player reports the new position before it reports `seeked`, so the position before the jump is remembered here:
// `_stable` follows the position while it moves in small steps (normal playback) and is left behind by a jump.
QtObject {
    id: root
    property QtObject player
    property var notify: null               // function(text, actionText, callback): the window's notice
    property real minJumpSec: 90

    property real _stable: 0
    property real _last: 0
    property bool _undoing: false
    property bool _anchored: false         // the first position after a book loads is where the listener is, not a jump

    function _clock(s) {
        s = Math.max(0, Math.round(s))
        var h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60), x = s % 60
        function p(n) { return (n < 10 ? "0" : "") + n }
        return h > 0 ? h + ":" + p(m) + ":" + p(x) : m + ":" + p(x)
    }

    property Connections _c: Connections {
        target: root.player
        ignoreUnknownSignals: true
        function onPositionChanged() {
            var p = root.player.positionSec
            if (!root._anchored || Math.abs(p - root._last) <= 5) { root._stable = p; root._anchored = true }
            root._last = p
        }
        function onBookIdChanged() { root._anchored = false }
        function onSeeked(sec) {
            var from = root._anchored ? root._stable : sec
            root._anchored = true
            root._stable = sec
            root._last = sec
            if (root._undoing) { root._undoing = false; return }
            if (!root.notify || Math.abs(sec - from) <= root.minJumpSec) return
            root.notify(qsTr("Jumped from %1").arg(root._clock(from)), qsTr("Undo"), function () {
                root._undoing = true
                root.player.seek(from)
            })
        }
    }
}
