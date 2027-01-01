// SPDX-License-Identifier: MIT
import QtQuick
import "../../qml/mock"
import "../../qml/mobile/onboarding"
import "../../qml/components"

// The sign-in onboarding on the mock session, no shell. Shared by the tests and the renderer (render/onboarding.cpp).
Item {
    id: scene
    width: 360; height: 800
    property alias session: session
    property alias page: page
    property alias platform: platform
    property alias invites: invites
    // the phone uses the colour tokens (Theme.useTokens), so the scene does too; the renderer sets "light" or "dark"
    property string scheme: "light"
    onSchemeChanged: Theme.schemeOverride = scheme
    Component.onCompleted: { Theme.isMobile = true; Theme.schemeOverride = scheme; Theme.windowWidth = width }
    onWidthChanged: Theme.windowWidth = width
    MockSession { id: session; loggedIn: false }
    MockPlatform { id: platform }
    MockInvites { id: invites }
    OnboardingPage { id: page; anchors.fill: parent; session: session; platform: platform; invites: invites }

    readonly property string addr: "https://books.example.com"
    function reset() {
        session.probeReset(); session.gatewayForget(); session.error = ""; session.busy = false
        page.step = 1; page.serverText = ""; page.userText = ""; page.passText = ""; page.localError = ""
        page.copied = false; page.claimOpen = false; page.awaitingProbe = false
        invites.clear(); session.inviteCalls = []; session.refetchCalls = 0
        page.inviteMode = false; page.inviteToken = ""; page.inviteGateway = ""; page.inviteOpen = false; page.inviteError = ""; page.resumePassword = false
    }
    function gw(phase) {
        page.serverText = addr
        session.probeSet("gateway", addr, "")
        session.gwSet({ phase: phase, userCode: phase === "waiting" ? "ABCD-2F7K" : "", fingerprint: "E94A-16C0-30A4-2E35-7427", secondsLeft: 582,
                        paired: phase === "approved", url: addr })
        page.step = 2
    }
    function direct(step) { page.serverText = addr; session.probeSet("direct", addr, ""); page.step = step }
    function show(name) {
        reset()
        switch (name) {
        case "s1-empty": break
        case "s1-checking": page.serverText = "books.example.com"; session.probeSet("checking", "https://books.example.com", ""); break
        case "s1-error": page.serverText = "books.example.com"
            session.probeSet("unreachable", "https://books.example.com", qsTr("Can’t reach %1. The server cannot be reached. Check the address and your connection.").arg("books.example.com")); break
        case "s1-http": page.serverText = "http://nas.example.com:13378"; break
        case "s2-waiting": gw("waiting"); break
        case "s2-approved": gw("approved"); break
        case "s2-denied": gw("denied"); break
        case "s2-expired": gw("expired"); break
        case "s2-direct": direct(2); break
        case "s3-empty": direct(3); break
        case "s3-error": direct(3); page.userText = "reader"; session.error = qsTr("The server rejected that username or password."); break
        }
    }
}
