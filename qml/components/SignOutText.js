// SPDX-License-Identifier: MIT
.pragma library

// The words of the sign-out confirmation, shared by the phone sheet and the desktop dialog so both say the same.
// `pending` is SyncNow.pendingCount: audio positions, finished marks and ebook positions not yet accepted by the server.
function body(pending) {
    if (pending > 0)
        return (pending === 1 ? qsTr("1 change from this device has not reached the server yet")
                              : qsTr("%1 changes from this device have not reached the server yet").arg(pending))
            + qsTr(" (listening positions, finished marks, ebook positions). Sync them first, or they stay on this device and are sent when this account signs in again. Downloaded books are kept for this account too.")
    return qsTr("Your listening progress is already on the server. Downloaded books are kept on this device for this account.")
}
// One line per other account that still has changes waiting on this device (SyncNow.heldQueues entry: {label, count}).
function heldText(entry) {
    const one = entry.count === 1
    if (!entry.label) return one ? qsTr("1 change is waiting for another account.") : qsTr("%1 changes are waiting for another account.").arg(entry.count)
    return one ? qsTr("1 change is waiting for %1.").arg(entry.label) : qsTr("%1 changes are waiting for %2.").arg(entry.count).arg(entry.label)
}
function syncAndSignOutText() { return qsTr("Sync now, then sign out") }
function signOutAnywayText() { return qsTr("Sign out without syncing") }
function failedText() { return qsTr("Could not sync everything, so you are still signed in. Try again, or sign out without syncing.") }
