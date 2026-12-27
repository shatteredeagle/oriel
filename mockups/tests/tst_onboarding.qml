import QtQuick
import QtTest
import "../onboarding"

// The sign-in onboarding sketch (phase 1, mock state source): step flow, Back at every step, the gateway states, sign-in error.
TestCase {
    id: tc
    name: "Onboarding"
    when: windowShown
    visible: true         // the TestCase item is hidden by default, which would hide everything under it
    width: 360; height: 800

    Component { id: sceneC; OnboardingScene { width: 360; height: 800 } }

    function scene() { var s = createTemporaryObject(sceneC, tc); verify(s); s.reset(); return s }
    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function texts(s) { var r = []; walk(s, function (x) { if (x.visible && typeof x.text === "string" && x.text.length) r.push(x.text) }); return r }
    function has(s, t) { return texts(s).indexOf(t) >= 0 }

    function test_direct_flow_with_back_at_every_step() {
        var s = scene()
        verify(has(s, "1 of 3"))
        s.flow.serverText = "books.example.com"
        s.flow.checkServer()
        compare(s.flow.probe, "checking")
        tryCompare(s.flow, "step", 2, 3000)
        compare(s.flow.probe, "direct")
        verify(has(s, "2 of 3")); verify(has(s, "Connected to books.example.com"))
        s.flow.continueFromConnected()
        verify(has(s, "3 of 3")); verify(has(s, "Sign in"))
        s.flow.back(); compare(s.flow.step, 2)
        s.flow.back(); compare(s.flow.step, 1)
        compare(s.flow.probe, "idle")
    }
    function test_unreachable_and_empty() {
        var s = scene()
        s.flow.checkServer()
        compare(s.flow.probe, "unreachable"); verify(has(s, "Enter the address of your server."))
        s.flow.serverText = "down.example.com"; s.flow.checkServer()
        tryCompare(s.flow, "probe", "unreachable", 3000)
        compare(s.flow.step, 1)
    }
    function test_http_warning_shows() {
        var s = scene()
        s.show("s1-http")
        verify(s.page.plainHttp)
        s.show("s1-empty")
        verify(!s.page.plainHttp)
    }
    function test_gateway_states() {
        var s = scene()
        s.flow.serverText = "gw.example.com"; s.flow.checkServer()
        tryCompare(s.flow, "gwPhase", "waiting", 4000)
        compare(s.flow.step, 2); verify(has(s, "ABCD-2F7K")); verify(has(s, "Copy code")); verify(has(s, "Share code"))
        s.show("s2-approved"); verify(has(s, "Approved. This device is connected through the gateway."))
        s.show("s2-denied"); verify(has(s, "The owner denied this request.")); verify(has(s, "Request access again"))
        s.show("s2-expired"); verify(has(s, "The code expired before it was approved.")); verify(has(s, "Get a new code"))
        s.flow.requestAccess(); tryCompare(s.flow, "gwPhase", "waiting", 3000)
        s.flow.changeServer(); compare(s.flow.step, 1)
    }
    function test_wrong_password() {
        var s = scene()
        s.show("s3-empty")
        s.flow.signIn("reader", "wrong")
        tryCompare(s.flow, "signInError", "The server rejected that username or password.", 3000)
        verify(has(s, "The server rejected that username or password."))
    }
}
