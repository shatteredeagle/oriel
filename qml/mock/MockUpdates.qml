// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::UpdateChecker (the `updates` context property, docs/updates.md). checkNow() and update() only count calls and
// move `state`; a test (or the demo) sets `nextState` / the fields first, then settles with `finish*()` where it wants a delay.
QtObject {
    id: u
    property string state: "idle"           // idle | checking | upToDate | available | error | downloading | verifying | installed | failed
    property string message: ""
    property string latestVersion: ""
    property string notes: ""
    property double progress: 0
    readonly property bool busy: state === "checking" || state === "downloading" || state === "verifying"
    property bool supported: true           // false: a Google Play copy, the whole section stays hidden
    property bool installVisible: true      // false on iOS
    property bool installable: true         // false: no file for this platform, the button says "Open release page"
    readonly property bool canUpdate: installVisible && supported && (state === "available" || state === "failed") && latestVersion.length > 0
    readonly property string actionText: installable ? qsTr("Update") : qsTr("Open release page")
    property bool restartPending: false
    property bool includePrereleases: false   // persisted as updates/includePrereleases by the real UpdateChecker
    property string currentVersion: "0.2.1"
    // what the next checkNow() finds: "latest" | "newer" | "offline" | "limited"
    property string nextResult: "latest"
    property int checkCalls: 0
    property int startupCalls: 0
    property int updateCalls: 0
    property int cancelCalls: 0
    property int restartCalls: 0
    signal updateFound(string version)

    function checkOnStart(enabled) { if (enabled === undefined) enabled = true; startupCalls++; if (!enabled) return false; _run(true); return true }
    function checkNow() { checkCalls++; _run(false) }
    function _run(startup) {
        state = "checking"; message = qsTr("Checking for updates...")
        if (nextResult === "newer") {
            latestVersion = "0.3.0"; notes = "A new reader theme and faster sync."
            state = "available"; message = qsTr("Version %1 is available").arg(latestVersion)
            if (startup) updateFound(latestVersion)
        } else if (nextResult === "offline") {
            latestVersion = ""; notes = ""; state = "error"; message = qsTr("Could not reach GitHub. Check your connection and try again.")
        } else if (nextResult === "limited") {
            latestVersion = ""; notes = ""; state = "error"; message = qsTr("GitHub is limiting requests from this connection right now. Try again in a little while.")
        } else {
            latestVersion = ""; notes = ""; state = "upToDate"; message = qsTr("You are on the latest version %1").arg(currentVersion)
        }
    }
    function update() { updateCalls++; if (!canUpdate) return; state = "downloading"; progress = 0.4; message = qsTr("Downloading oriel-0.3.0 (40%)") }
    function cancel() { cancelCalls++; state = "available"; message = qsTr("Version %1 is available").arg(latestVersion) }
    function restart() { restartCalls++ }
    function finishInstall() { state = "installed"; progress = 1; message = qsTr("The Android installer is open. Confirm there to finish the update.") }
    function finishFailure(text) { state = "failed"; message = text }
}
