// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::SyncNow. syncNow() goes "syncing"; the test (or `autoFinish`) settles it with finish(ok, error).
QtObject {
    id: s
    property string state: "idle"           // idle | syncing | synced | error
    property string error: ""
    property double lastSyncedMs: 0
    property int calls: 0
    property int pendingCount: 0            // changes waiting on this device; a good pass clears it unless keepPending
    property bool keepPending: false
    property var heldQueues: []             // [{label, count}] of other accounts
    onHeldQueuesChanged: changed()
    function refreshPending() {}
    onPendingCountChanged: changed()
    property bool refuseToStart: false      // like SyncNow::syncNow() when it cannot start ("Sign in to sync."): straight to error
    property bool autoFinish: false         // true: succeeds after a short delay (demo / render)
    readonly property bool busy: state === "syncing"
    signal changed()
    onStateChanged: changed()
    onErrorChanged: changed()
    onLastSyncedMsChanged: changed()
    function syncNow() {
        if (busy) return
        calls += 1
        if (refuseToStart) { error = "Sign in to sync."; state = "error"; return }
        error = ""
        state = "syncing"
        if (autoFinish) done.restart()
    }
    function finish(ok, err) {
        if (ok) { if (!keepPending) pendingCount = 0; lastSyncedMs = Date.now(); state = "synced" }
        else { error = err || "Server unreachable"; state = "error" }
    }
    property Timer done: Timer { interval: 600; onTriggered: s.finish(true) }
}
