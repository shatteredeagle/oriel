import QtQuick
import QtTest
import "../../qml/mock"
import "../../qml/mobile"
import "../onboarding"

// The invite variant of the phone sign-in (qml/mobile/onboarding/OnboardingPage.qml): the link or code fills the address, step 2 is
// "Choose a password", step 3 waits for the owner and then signs in by itself; the direct and gateway-code paths are in tst_onboarding.qml.
// Also Settings, Ebook sync: "Set up by your server" with Refetch.
TestCase {
    id: tc
    name: "OnboardingInvite"
    when: windowShown
    visible: true
    width: 360; height: 800

    Component { id: sceneC; OnboardingScene { width: 360; height: 800 } }
    Component { id: appC; MockMobileMain {} }

    function scene() { var s = createTemporaryObject(sceneC, tc); verify(s); s.reset(); return s }
    function walk(item, fn) { fn(item); for (var i = 0; i < item.children.length; ++i) walk(item.children[i], fn) }
    function texts(s) { var r = []; walk(s, function (x) { if (x.visible && typeof x.text === "string" && x.text.length) r.push(x.text) }); return r }
    function has(s, t) { return texts(s).indexOf(t) >= 0 }
    function btn(s, name) { var r = null; walk(s, function (x) { if (!r && x.visible && x.Accessible && x.Accessible.name === name) r = x }); return r }
    function field(s, name) { var r = null; walk(s, function (x) { if (!r && x.visible && x.Accessible && x.Accessible.name === name && x.inputMethodHints !== undefined) r = x }); return r }
    function byObj(item, name) { var r = null; walk(item, function (x) { if (!r && x.objectName === name) r = x }); return r }
    readonly property string link: "https://gw.example.com/i/AbCdEfGh12345678"

    function choose(s, pw) {
        field(s, "New password").text = pw
        field(s, "Confirm new password").text = pw
        btn(s, "Continue: ask the owner to approve").clicked()
    }

    function test_link_fills_the_address_and_asks_for_a_password() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        compare(s.page.inviteMode, true)
        compare(s.page.step, 2)
        compare(s.page.serverText, "https://gw.example.com")
        verify(has(s, "2 of 3")); verify(has(s, "Choose a password")); verify(has(s, "Invited to gw.example.com"))
        verify(field(s, "New password")); verify(field(s, "Confirm new password"))
        verify(!field(s, "Username"), "no Audiobookshelf user step")
        verify(!btn(s, "Copy the pairing code"), "no pairing code")
        compare(s.session.probeCalls, 0, "the invite skips the probe")
        compare(s.invites.pending, false, "taken")
    }
    function test_confirm_step_sends_nothing_and_keeps_the_pairing() {
        var s = scene()
        s.session.gwSet({ paired: true, phase: "approved", url: "https://home.example.org" })
        s.invites.deliver(tc.link)
        compare(s.page.step, 2); compare(s.page.inviteConfirm, true)
        verify(has(s, "gw.example.com"), "host shown")
        verify(has(s, "Join this server?"))
        verify(has(s, "You are connected to home.example.org. Joining gw.example.com replaces that connection."))
        verify(btn(s, "Join gw.example.com").height >= 48); verify(btn(s, "This is not my server: drop the invite").height >= 48)
        verify(!field(s, "New password"), "no password before the confirmation")
        compare(s.session.probeCalls, 0)
        compare(s.session.gw.paired, true, "the stored pairing is untouched")
        btn(s, "This is not my server: drop the invite").clicked()
        compare(s.page.step, 1); compare(s.page.inviteMode, false); compare(s.page.inviteToken, "")
        compare(s.session.gw.paired, true)
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        verify(field(s, "New password"))
        compare(s.session.gw.paired, true, "still paired until the password step is sent")
    }
    function test_password_fields_are_accessible_and_validated() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        var p = field(s, "New password"), c = field(s, "Confirm new password")
        compare(p.echoMode, TextInput.Password); compare(c.echoMode, TextInput.Password)
        verify(p.inputMethodHints & Qt.ImhSensitiveData); verify(p.inputMethodHints & Qt.ImhNoPredictiveText)
        verify(p.height >= 48 && c.height >= 48)
        verify(btn(s, "Continue: ask the owner to approve").height >= 48)
        p.text = "short"; c.text = "short"; s.page.submitPassword()
        compare(s.page.localError, "Choose a password with at least 8 characters.")
        verify(has(s, "Choose a password with at least 8 characters."))
        p.text = "long enough pw"; c.text = "different one"; s.page.submitPassword()
        compare(s.page.localError, "The two passwords are not the same.")
        compare(s.session.inviteCalls.length, 0, "nothing is sent while the form is wrong")
        walk(s, function (x) { if (x.Accessible && x.Accessible.name === "Show password" && x.checked !== undefined) x.checked = true })
        compare(p.echoMode, TextInput.Normal); compare(c.echoMode, TextInput.Normal)
    }
    function test_password_goes_to_the_session_once_and_is_cleared() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        tc.choose(s, "correct horse battery")
        compare(s.session.inviteCalls.length, 1)
        compare(s.session.inviteCalls[0].url, "https://gw.example.com")
        compare(s.session.inviteCalls[0].token, "AbCdEfGh12345678")
        compare(s.session.inviteCalls[0].password, "correct horse battery")
        compare(s.page.step, 3)
        verify(has(s, "Waiting for the owner"))
        verify(has(s, "Waiting for the owner. Oriel checks by itself and moves on as soon as the owner approves."))
        verify(has(s, "E94A-16C0-30A4-2E35-7427"), "the key fingerprint is shown for the owner to compare")
        compare(s.page.inviteToken, "", "the token is dropped once it was used")
        compare(field(s, "New password"), null, "the password fields are gone")
        verify(btn(s, "Cancel this invite and go back to the first step"))
        verify(!btn(s, "Copy the pairing code"))
    }
    function test_waiting_then_approved_then_signed_in() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        tc.choose(s, "correct horse battery")
        s.session.inviteSet("finishing", "")
        tryVerify(function () { return has(s, "Approved. Setting up your account…") }, 2000)
        verify(s.platform.announcements.indexOf("Approved. Setting up your account…") >= 0, "read aloud")
        verify(!btn(s, "Cancel this invite and go back to the first step"), "no way out while the account is made")
        verify(!btn(s, "Cancel and go back to step 1"))
        s.session.inviteSet("signingIn", "")
        tryVerify(function () { return has(s, "Your account is ready. Signing in…") }, 2000)
        s.session.inviteDone("correct horse battery")
        tryCompare(s.session, "loggedIn", true, 3000)
        compare(s.session.username, "chuck")
    }
    function test_bad_invite_is_named_and_start_over_works() {
        var s = scene()
        s.invites.deliver("https://gw.example.com/i/badTokenBadToken")
        btn(s, "Join gw.example.com").clicked()      // the confirm step comes first
        tc.choose(s, "correct horse battery")
        verify(has(s, "That invite is wrong, already used or has expired. Ask the owner for a new one."))
        verify(has(s, "This invite did not work"))
        btn(s, "Start over: go back to the first step").clicked()
        compare(s.page.step, 1); compare(s.page.inviteMode, false)
        verify(s.session.gw.invite === undefined || !s.session.gw.invite.active || s.session.gw.phase === "none")
    }
    function test_finish_failure_offers_try_again() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        tc.choose(s, "correct horse battery")
        s.session.inviteSet("retry", qsTr("The server could not create your account just now. Nothing was lost; try again in a moment."))
        verify(has(s, "The server could not create your account just now. Nothing was lost; try again in a moment."))
        verify(btn(s, "Try again: set up the account").height >= 48)
        btn(s, "Try again: set up the account").clicked()
        tryVerify(function () { return has(s, "Approved. Setting up your account…") }, 2000)
    }
    function test_restart_after_approval_asks_for_the_password_again() {
        var s = scene()
        // the app was closed after the owner approved: the core says "password" and the page comes up in the middle of the invite
        s.session.inviteSet("password", "")
        compare(s.page.inviteMode, true)
        compare(s.page.step, 2)
        verify(has(s, "Choose your password again"))
        verify(has(s, "You are approved. Choose your password again; Oriel does not keep it while the app is closed."))
        field(s, "New password").text = "password again"
        field(s, "Confirm new password").text = "password again"
        btn(s, "Continue: send this password").clicked()
        compare(s.session.inviteCalls.length, 1)
        compare(s.session.inviteCalls[0].password, "password again")
        compare(s.session.inviteCalls[0].token, undefined, "no second redeem")
        compare(s.page.step, 3)
    }
    function test_restart_while_waiting_shows_the_waiting_screen() {
        var s = scene()
        s.session.inviteSet("waiting", "")
        compare(s.page.step, 3)
        verify(has(s, "Waiting for the owner"))
    }
    function test_paste_field_link_and_code() {
        var s = scene()
        verify(!field(s, "Invite link or code"), "closed at first")
        btn(s, "Have an invite: paste the link or type the code").clicked()
        var f = field(s, "Invite link or code"); verify(f)
        verify(f.height >= 48)
        f.text = "hello"; btn(s, "Use this invite").clicked()
        verify(has(s, "That is not an Oriel invite. Paste the whole link the owner sent, or type the code with the server address."))
        compare(s.page.step, 1)
        f.text = "ABCD-EFGH"; btn(s, "Use this invite").clicked()
        verify(has(s, "Enter the server address first, then the invite code."))
        s.page.serverText = "gw.example.com"
        f.text = "abcd efgh"; btn(s, "Use this invite").clicked()
        compare(s.page.step, 2); compare(s.page.inviteToken, "ABCD-EFGH"); compare(s.page.inviteGateway, "https://gw.example.com")
        btn(s, "Join gw.example.com").clicked()      // the confirm step comes first
        tc.choose(s, "correct horse battery")
        compare(s.session.inviteCalls[0].token, "ABCD-EFGH")
    }
    function test_link_for_another_server_than_typed_is_refused() {
        var s = scene()
        btn(s, "Have an invite: paste the link or type the code").clicked()
        s.page.serverText = "other.example.com"
        field(s, "Invite link or code").text = tc.link
        btn(s, "Use this invite").clicked()
        verify(has(s, "This invite is for a different server than the address you entered. Clear the address, or ask for the right invite."))
        compare(s.page.step, 1)
    }
    function test_malformed_system_link_shows_its_error_on_step_1() {
        var s = scene()
        s.invites.deliver("oriel://invite?u=https://gw.example.com")
        compare(s.page.step, 1)
        verify(has(s, "That is not an Oriel invite. Paste the whole link the owner sent, or type the code with the server address."))
    }
    function test_back_from_the_password_step_and_from_waiting() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        btn(s, "Back to step 1, change the invite or server").clicked()
        compare(s.page.step, 1); compare(s.page.inviteMode, false)
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        tc.choose(s, "correct horse battery")
        btn(s, "Cancel and go back to step 1").clicked()
        compare(s.page.step, 1); compare(s.page.inviteMode, false)
        compare(s.session.gw.invite === undefined || s.session.gw.phase === "none", true)
    }
    function test_sign_in_myself_after_a_failed_automatic_sign_in() {
        var s = scene()
        s.invites.deliver(tc.link)
        btn(s, "Join gw.example.com").clicked()
        tc.choose(s, "correct horse battery")
        s.session.inviteSet("signingIn", "")
        s.session.gwSet({ invite: undefined })          // the invite is over; the sign-in then failed
        s.session.error = "The server rejected that username or password."
        tryVerify(function () { return btn(s, "Sign in with your user name and password") !== null }, 2000)
        btn(s, "Sign in with your user name and password").clicked()
        compare(s.page.inviteMode, false); compare(s.page.step, 3)
        compare(s.page.userText, "chuck")
    }
    function test_existing_paths_are_not_touched_by_the_invite_field() {
        var s = scene()
        s.page.serverText = "books.example.com"; s.page.checkServer()
        tryCompare(s.page, "step", 2, 3000)
        compare(s.page.inviteMode, false)
        verify(btn(s, "Continue to sign in"))
        var g = scene()
        g.page.serverText = "gw.example.com"; g.page.checkServer()
        tryCompare(g.page, "gwPhase", "waiting", 3000)
        verify(has(g, "ABCD-2F7K")); compare(g.page.inviteMode, false)
    }

    // ---------------------------------------------------------------- Settings, Ebook sync
    function settingsPage(a) {
        a.selectTab(3)
        return a.currentStack.currentItem
    }
    function test_settings_shows_set_up_by_server_and_refetch() {
        var a = createTemporaryObject(appC, null); verify(a)
        a.width = 360; a.height = 800
        a.reader.serverUrl = "https://gw.example.com/koreader"; a.reader.user = "chuck"; a.reader.managedByServer = true
        var st = settingsPage(a)
        var managed = null
        tryVerify(function () { managed = byObj(st, "bbManaged"); return managed !== null && managed.visible }, 3000)
        verify(texts(managed).indexOf("Set up by your server") >= 0)
        verify(!field(st, "Ebook sync password"), "no empty password field")
        var rf = byObj(st, "bbRefetch"); verify(rf); verify(rf.height >= 48)
        rf.clicked()
        compare(a.session.refetchCalls, 1)
        tryVerify(function () { return texts(managed).indexOf("Ebook sync login fetched from your server.") >= 0 }, 2000)
        // manual override stays possible
        byObj(st, "bbManual").clicked()
        tryVerify(function () { return field(st, "Ebook sync password") !== null }, 2000)
        verify(!managed.visible)
    }
    function test_adopted_account_login_arrives_silently() {
        // an existing account linked by the owner: the login is stored by the app itself, Settings shows only the quiet "Set up by your server"
        var a = createTemporaryObject(appC, null); verify(a)
        a.width = 360; a.height = 800
        a.reader.serverUrl = "https://gw.example.com/koreader"; a.reader.user = "chuck"; a.reader.managedByServer = true
        var st = settingsPage(a)
        var managed = null
        tryVerify(function () { managed = byObj(st, "bbManaged"); return managed !== null && managed.visible }, 3000)
        var msg = byObj(st, "bbRefetchMessage"); verify(msg)
        verify(!msg.visible, "no message, no banner: nothing extra on success")
        compare(a.session.refetchCalls, 0)
        verify(!field(st, "Ebook sync password"))
    }
    function test_settings_without_a_server_login_shows_the_fields() {
        var a = createTemporaryObject(appC, null); verify(a)
        a.width = 360; a.height = 800
        var st = settingsPage(a)
        tryVerify(function () { return field(st, "Ebook sync password") !== null }, 3000)
        var managed = byObj(st, "bbManaged"); verify(managed); verify(!managed.visible)
    }
}
