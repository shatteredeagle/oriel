// SPDX-License-Identifier: MIT
import QtQuick

// MOCK state source for the three-step sign-in sketch (qml/mobile/onboarding/OnboardingPage.qml). Not wired into the app.
// It stands for the object Phase 2 will build on top of Session (probe + sign-in) and GatewayManager (pairing).
// Address rules for the mock: "down" in the address is unreachable, "gw" is a gateway, anything else is a direct server.
// Password "wrong" is refused. The scene harness (mockups/onboarding/OnboardingScene.qml) sets the fields directly.
QtObject {
    id: flow
    property int step: 1                     // 1 server, 2 connect and approve, 3 sign in
    property bool canLeave: false            // Back on step 1 only exists when the page was opened from Settings (add a server)
    property string serverText: ""
    property string probe: "idle"            // idle | checking | direct | gateway | unreachable
    property string probeError: ""
    property string host: ""
    property string gwPhase: "none"          // none | starting | waiting | approved | denied | expired | offline
    property string userCode: ""
    property string fingerprint: ""
    property int secondsLeft: 0
    property bool copied: false
    property bool claimOpen: false
    property string signInError: ""
    property bool busy: false
    property string username: ""             // remembered, not secret

    function checkServer() {
        signInError = ""
        if (!serverText.trim().length) { probe = "unreachable"; probeError = qsTr("Enter the address of your server."); return }
        probe = "checking"; probeError = ""; probeTimer.restart()
    }
    function changeServer() { gwPhase = "none"; userCode = ""; probe = "idle"; probeError = ""; step = 1 }
    function back() { if (step === 3) step = 2; else if (step === 2) changeServer() }
    function requestAccess() { gwPhase = "starting"; userCode = ""; waitTimer.restart() }
    function cancelRequest() { changeServer() }
    function copyCode() { copied = true }
    function shareCode() { copied = false }
    function continueFromConnected() { step = 3 }
    function signIn(user, pass) {
        signInError = ""; busy = true; signTimer.user = user; signTimer.pass = pass; signTimer.restart()
    }

    property Timer probeTimer: Timer {
        interval: 900
        onTriggered: {
            var u = flow.serverText
            flow.host = u.replace(/^[a-z]+:\/\//i, "").replace(/\/.*$/, "")
            if (u.indexOf("down") >= 0) { flow.probe = "unreachable"; flow.probeError = qsTr("Can’t reach %1. Check the address and your network connection.").arg(flow.host) }
            else if (u.indexOf("gw") >= 0) { flow.probe = "gateway"; flow.step = 2; flow.requestAccess() }
            else { flow.probe = "direct"; flow.step = 2 }
        }
    }
    property Timer waitTimer: Timer {
        interval: 500
        onTriggered: { flow.gwPhase = "waiting"; flow.userCode = "ABCD-2F7K"; flow.fingerprint = "E94A-16C0-30A4-2E35-7427"; flow.secondsLeft = 582 }
    }
    property Timer signTimer: Timer {
        property string user; property string pass
        interval: 700
        onTriggered: {
            flow.busy = false
            if (pass === "wrong") flow.signInError = qsTr("The server rejected that username or password.")
            else flow.username = user
        }
    }
}
