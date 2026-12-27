// SPDX-License-Identifier: MIT
import QtQuick
import "../../qml/mock"
import "../../qml/mobile/onboarding"
import "../../qml/components"

// The onboarding sketch on the mock state source, no shell. Shared by the tests and the renderer (render/onboarding.cpp).
Item {
    id: scene
    width: 360; height: 800
    property alias flow: flow
    property alias page: page
    // the phone uses the colour tokens (Theme.useTokens), so the scene does too; the renderer sets "light" or "dark"
    property string scheme: "light"
    onSchemeChanged: Theme.schemeOverride = scheme
    Component.onCompleted: { Theme.isMobile = true; Theme.schemeOverride = scheme; Theme.windowWidth = width }
    onWidthChanged: Theme.windowWidth = width
    MockOnboarding { id: flow }
    OnboardingPage { id: page; anchors.fill: parent; flow: flow }

    function reset() {
        flow.probeTimer.stop(); flow.waitTimer.stop(); flow.signTimer.stop()
        flow.step = 1; flow.serverText = ""; flow.probe = "idle"; flow.probeError = ""; flow.gwPhase = "none"; flow.userCode = ""
        flow.signInError = ""; flow.busy = false; flow.copied = false; flow.claimOpen = false; flow.username = ""
    }
    function gw(phase) {
        flow.serverText = "https://books.example.com"; flow.host = "books.example.com"; flow.probe = "gateway"; flow.step = 2
        flow.userCode = "ABCD-2F7K"; flow.fingerprint = "E94A-16C0-30A4-2E35-7427"; flow.secondsLeft = 582; flow.gwPhase = phase
    }
    function direct(step) {
        flow.serverText = "https://books.example.com"; flow.host = "books.example.com"; flow.probe = "direct"
        flow.step = step
    }
    function show(name) {
        reset()
        switch (name) {
        case "s1-empty": break
        case "s1-checking": flow.serverText = "books.example.com"; flow.probe = "checking"; break
        case "s1-error": flow.serverText = "books.example.com"; flow.host = "books.example.com"; flow.probe = "unreachable"
            flow.probeError = qsTr("Can’t reach %1. Check the address and your network connection.").arg("books.example.com"); break
        case "s1-http": flow.serverText = "http://192.168.1.20:13378"; break
        case "s2-waiting": gw("waiting"); break
        case "s2-approved": gw("approved"); break
        case "s2-denied": gw("denied"); break
        case "s2-expired": gw("expired"); break
        case "s2-direct": direct(2); break
        case "s3-empty": direct(3); break
        case "s3-error": direct(3); flow.username = "reader"; flow.signInError = qsTr("The server rejected that username or password."); break
        }
    }
}
