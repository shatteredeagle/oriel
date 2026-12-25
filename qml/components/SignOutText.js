// SPDX-License-Identifier: MIT
.pragma library

// The words of the sign-out confirmation, shared by the phone sheet and the desktop dialog so both say the same.
// `pending` is SyncNow.pendingCount: audio positions, finished marks and ebook positions not yet accepted by the server.
function body(pending) {
    if (pending > 0)
        return qsTr("%n change(s) from this device have not reached the server yet (listening positions, finished marks, ebook positions). Sync them first, or they stay on this device and are sent when this account signs in again. Downloaded books are kept for this account too.", "", pending)
    return qsTr("Your listening progress is already on the server. Downloaded books are kept on this device for this account.")
}
// One line per other account that still has changes waiting on this device (SyncNow.heldQueues entry: {label, count}).
function heldText(entry) {
    if (!entry.label) return qsTr("%n change(s) are waiting for another account.", "", entry.count)
    return qsTr("%n change(s) are waiting for %1.", "", entry.count).arg(entry.label)
}
function syncAndSignOutText() { return qsTr("Sync now, then sign out") }
function signOutAnywayText() { return qsTr("Sign out without syncing") }
function failedText() { return qsTr("Could not sync everything, so you are still signed in. Try again, or sign out without syncing.") }
