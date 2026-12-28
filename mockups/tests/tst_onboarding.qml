import QtQuick
import QtTest
import "../onboarding"

// The three-step phone sign-in (qml/mobile/onboarding/OnboardingPage.qml) on the mock session: the step flow and Back at every step,
// the probe answers, the http caution, the gateway states, the claim code link, sign-in errors, announcements, keyboard overlap.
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
    function btn(s, name) { var r = null; walk(s, function (x) { if (!r && x.visible && x.Accessible && x.Accessible.name === name) r = x }); return r }
    function field(s, name) { var r = null; walk(s, function (x) { if (!r && x.visible && x.Accessible && x.Accessible.name === name && x.inputMethodHints !== undefined) r = x }); return r }

    function test_direct_flow_with_back_at_every_step() {
        var s = scene()
        verify(has(s, "1 of 3"))
        verify(!btn(s, "Back to step 1, change the server"), "no Back on step 1 at first launch")
        s.page.serverText = "books.example.com"
        s.page.checkServer()
        compare(s.session.probeCalls, 1)
        tryCompare(s.page, "step", 2, 3000)
        compare(s.page.serverText, "https://books.example.com", "the address as it will be used")
        verify(has(s, "2 of 3")); verify(has(s, "Connected to books.example.com"))
        verify(btn(s, "Continue to sign in").height >= 48)
        btn(s, "Continue to sign in").clicked()
        verify(has(s, "3 of 3")); verify(has(s, "Sign in"))
        btn(s, "Back to step 2, connect").clicked(); compare(s.page.step, 2)
        btn(s, "Back to step 1, change the server").clicked(); compare(s.page.step, 1)
        compare(s.page.probeState, "idle")
    }
    function test_step3_shows_connected_line_for_direct_and_gateway() {
        var s = scene()
        s.page.serverText = "books.example.com"; s.page.checkServer()
        tryCompare(s.page, "step", 2, 3000)
        btn(s, "Continue to sign in").clicked()
        verify(has(s, "3 of 3")); verify(has(s, "Connected to books.example.com"), "direct path")
        var g = scene()
        g.page.serverText = "gw.example.com"; g.page.checkServer()
        tryCompare(g.page, "gwPhase", "waiting", 3000)
        g.session.gatewayDecide("approved")
        tryCompare(g.page, "step", 3, 4000)
        verify(has(g, "Connected to gw.example.com"), "gateway path")
    }
    function test_approval_advances_by_itself_and_back_cancels_the_timer() {
        var s = scene()
        s.page.serverText = "gw.example.com"; s.page.checkServer()
        tryCompare(s.page, "gwPhase", "waiting", 3000)
        s.session.gatewayDecide("approved")
        tryCompare(s.page, "gwPhase", "approved", 2000)
        compare(s.page.step, 2)
        verify(has(s, "Approved. This device is connected through the gateway."), "message visible during the pause")
        verify(btn(s, "Continue to sign in"), "Continue stays as fallback")
        tryCompare(s.page, "step", 3, 4000)
        // Back from the approved screen before the pause ends: stays put
        var b = scene()
        b.page.serverText = "gw.example.com"; b.page.checkServer()
        tryCompare(b.page, "gwPhase", "waiting", 3000)
        b.session.gatewayDecide("approved")
        tryCompare(b.page, "gwPhase", "approved", 2000)
        b.page.back()
        compare(b.page.step, 1)
        wait(2200)
        compare(b.page.step, 1, "timer cancelled by Back")
    }
    function test_empty_unreachable_and_not_a_server() {
        var s = scene()
        s.page.checkServer()
        verify(has(s, "Enter the address of your server.")); compare(s.session.probeCalls, 0)
        s.page.serverText = "down.example.com"; s.page.checkServer()
        tryVerify(function () { return s.page.probeState === "unreachable" }, 3000)
        compare(s.page.step, 1)
        verify(has(s, "Can’t reach down.example.com. The server cannot be reached. Check the address and your connection."))
        s.page.serverText = "bare.example.com"; s.page.checkServer()
        tryVerify(function () { return s.page.probeState === "refused" }, 3000)
        compare(s.page.step, 1)
        s.page.serverText = "html.example.com"; s.page.checkServer()
        tryVerify(function () { return s.page.probeState === "notabs" }, 3000)
        verify(has(s, "Something answered at this address, but it does not look like an Audiobookshelf server."))
    }
    function test_http_warning_is_amber_and_does_not_block() {
        var s = scene()
        s.show("s1-http")
        verify(s.page.plainHttp)
        s.page.checkServer()
        compare(s.session.probeCalls, 1, "Continue still works")
        s.show("s1-empty")
        verify(!s.page.plainHttp)
    }
    function test_gateway_states_and_wording() {
        var s = scene()
        s.page.serverText = "gw.example.com"; s.page.checkServer()
        tryCompare(s.page, "step", 2, 3000)
        tryCompare(s.page, "gwPhase", "waiting", 3000)
        verify(has(s, "Get this device approved"))
        verify(has(s, "ABCD-2F7K")); verify(btn(s, "Copy the pairing code")); verify(btn(s, "Share the pairing code with the owner"))
        verify(btn(s, "Copy the pairing code").height >= 48 && btn(s, "Cancel this request and enter another server address"))
        verify(has(s, "Waiting for approval. Oriel checks by itself and moves on as soon as the owner approves."))
        btn(s, "Copy the pairing code").clicked()
        verify(s.page.copied); verify(has(s, "Code copied."))
        compare(s.platform.announcements[s.platform.announcements.length - 1], "Code copied.")
        s.show("s2-approved"); verify(has(s, "Approved. This device is connected through the gateway.")); verify(btn(s, "Continue to sign in"))
        s.show("s2-denied"); verify(has(s, "The owner denied this request.")); verify(btn(s, "Request access again"))
        s.show("s2-expired"); verify(has(s, "The code expired before it was approved.")); verify(btn(s, "Get a new pairing code"))
        btn(s, "Get a new pairing code").clicked()
        compare(s.session.gw.phase, "waiting")
        btn(s, "Cancel this request and enter another server address").clicked()
        compare(s.page.step, 1); compare(s.session.gw.phase, "none")
    }
    function test_state_changes_are_announced() {
        var s = scene()
        s.show("s2-waiting")
        s.session.gatewayDecide("approved")
        tryVerify(function () { return s.platform.announcements.indexOf("Approved. This device is connected through the gateway.") >= 0 }, 2000)
        s.session.gatewayDecide("denied")
        tryVerify(function () { return s.platform.announcements.indexOf("The owner denied this request.") >= 0 }, 2000)
    }
    function test_share_text_goes_to_the_platform() {
        var s = scene()
        s.show("s2-waiting")
        btn(s, "Share the pairing code with the owner").clicked()
        verify(s.platform.lastShared.indexOf("ABCD-2F7K") >= 0 && s.platform.lastShared.indexOf("E94A-16C0-30A4-2E35-7427") >= 0)
    }
    function test_claim_link_opens_the_claim_field_and_claims() {
        var s = scene()
        s.show("s2-waiting")
        verify(!field(s, "One-time claim code"))
        btn(s, "First device: enter the owner's one-time claim code").clicked()
        var f = field(s, "One-time claim code"); verify(f)
        f.text = "ABCDE-FGHJK"
        btn(s, "Claim this device with the one-time code").clicked()
        compare(s.session.gw.phase, "approved")
    }
    function test_sign_in_errors_and_fields() {
        var s = scene()
        s.show("s3-empty")
        s.page.userText = ""; s.page.passText = ""
        s.page.submit(); compare(s.page.shownError, "Enter your username.")
        s.page.userText = "me"; s.page.submit(); compare(s.page.shownError, "Enter your password.")
        var pw = field(s, "Password")
        compare(pw.echoMode, TextInput.Password)
        verify(pw.inputMethodHints & Qt.ImhSensitiveData); verify(pw.inputMethodHints & Qt.ImhNoPredictiveText)
        var u = field(s, "Username"); verify(u.inputMethodHints & Qt.ImhNoAutoUppercase)
        verify(pw.height >= 48 && u.height >= 48)
        walk(s, function (x) { if (x.Accessible && x.Accessible.name === "Show password" && x.checked !== undefined) x.checked = true })
        compare(pw.echoMode, TextInput.Normal)
        s.page.passText = "wrong"; s.page.submit()
        compare(s.session.busy, true)
        tryVerify(function () { return s.page.shownError === "The server rejected that username or password." }, 3000)
        compare(s.platform.announcements[s.platform.announcements.length - 1], "The server rejected that username or password.")
    }
    function test_sign_in_uses_the_probed_address() {
        var s = scene()
        s.page.serverText = "books.example.com"; s.page.checkServer()
        tryCompare(s.page, "step", 2, 3000)
        s.page.step = 3
        s.page.userText = "me"; s.page.passText = "pw"; s.page.submit()
        tryCompare(s.session, "loggedIn", true, 3000)
        compare(s.session.serverUrl, "https://books.example.com")
    }
    function test_keyboard_overlap_is_capped_and_ignores_bogus_rectangles() {
        var s = scene()
        s.page.imVisibleOverride = true
        s.page.keyboardRectOverride = { x: 0, y: 0, width: 360, height: 5000 }
        verify(s.page.keyboardOverlap <= s.page.height * 0.55 + 0.5)
        s.page.keyboardRectOverride = { x: 0, y: 0, width: 0, height: 0 }
        compare(s.page.keyboardOverlap, 0)
        s.page.imVisibleOverride = false
        compare(s.page.keyboardOverlap, 0)
    }
    function test_note_and_saved_values_are_filled() {
        var s = scene()
        s.page.note = "Couldn’t read your saved sign-in yet."
        verify(has(s, "Couldn’t read your saved sign-in yet."))
        s.session.serverUrl = "https://saved.example.com"; s.session.username = "mia"
        s.page.fill()
        compare(s.page.serverText, "https://saved.example.com"); compare(s.page.userText, "mia")
        compare(s.page.passText, "", "no password is remembered")
        compare(s.page.step, 1)
    }
    function test_advanced_token_fields_are_there() {
        var s = scene()
        verify(!btn(s, "Cloudflare Access Client ID"))
        btn(s, "Advanced: Cloudflare Access token").clicked()
        verify(btn(s, "Cloudflare Access Client ID")); verify(btn(s, "Cloudflare Access Client Secret"))
        verify(!btn(s, "Request access from the gateway"), "token fields only, no gateway panel")
    }
}
