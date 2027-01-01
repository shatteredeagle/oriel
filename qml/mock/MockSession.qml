// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::Session. "wrong" as password and a URL containing "down"
// produce the two error messages the real client is expected to give.
// libraries / currentLibraryId / selectLibrary() are contract requests.
QtObject {
    id: s
    property string serverUrl: "https://abs.example.com"
    property string username: "reader"
    property bool loggedIn: true
    property string error: ""
    property bool busy: false

    // Remote access (Cloudflare Access service token). "bad" as the secret is refused, as a malformed token is by the real one.
    property bool remoteAccessConfigured: false
    property string remoteAccessHint: ""
    property bool remoteAccessBlocked: false
    property string remoteAccessError: ""
    property bool ready: true             // false while the saved session is being restored (tests)
    signal accessChanged()
    function setRemoteAccess(idOrToken, secret) {
        var id = idOrToken, sec = secret
        if (sec === "" && idOrToken.indexOf(":") > 0) { id = idOrToken.split(":")[0]; sec = idOrToken.substring(idOrToken.indexOf(":") + 1) }
        if (id === "" || sec === "" || sec === "bad") {
            remoteAccessError = qsTr("Enter the Client ID and the Client Secret, or paste id:secret.")
        } else {
            remoteAccessError = ""; remoteAccessConfigured = true; remoteAccessBlocked = false
            remoteAccessHint = id.replace(/\.access$/, "").slice(-4)
        }
        accessChanged()
    }
    function clearRemoteAccess() { remoteAccessConfigured = false; remoteAccessHint = ""; remoteAccessError = ""; accessChanged() }

    // Oriel gateway (GatewayManager::json). Requests: "bad" in the address fails, "deny" is denied, anything else waits (the test
    // calls gatewayDecide("approved"|"denied"|"expired"|"revoked")).
    property var gw: ({ phase: "none", paired: false, url: "", canApprove: false, userCode: "", fingerprint: "", deviceId: "", secondsLeft: 0,
                        message: "", claimable: false, claiming: false, qr: [], qrText: "", keyKind: "software",
                        approveBusy: false, approveOk: false, approveMessage: "", resumed: false,
                        pending: [], devices: [], devicesBusy: false, devicesLoaded: false, devicesMessage: "" })
    readonly property string gatewayJson: JSON.stringify(gw)
    signal gatewayChanged()
    function gwSet(o) { var n = {}; for (var k in gw) n[k] = gw[k]; for (var j in o) n[j] = o[j]; gw = n; gatewayChanged() }
    function gatewayRequestAccess(url) {
        if (url.trim() === "") { gwSet({ phase: "error", message: qsTr("Enter the gateway address (for example https://oriel.example.com).") }); return }
        if (url.indexOf("bad") >= 0) { gwSet({ phase: "error", message: qsTr("Could not reach the gateway. Check the address and your connection.") }); return }
        var rows = []
        for (var y = 0; y < 25; y++) { var r = ""; for (var x = 0; x < 25; x++) r += ((x * 7 + y * 3 + (x * y)) % 5 < 2 || (x < 7 && y < 7)) ? "1" : "0"; rows.push(r) }
        gwSet({ phase: "waiting", paired: false, url: url, userCode: "ABCD-2F7K", fingerprint: "E94A-16C0-30A4-2E35-7427", deviceId: "dev_mock1", secondsLeft: 600,
                claimable: true, qr: rows, qrText: "oriel-gateway://pair?u=" + url + "&d=dev_mock1", message: "" })
    }
    function gatewayCancel() { gwSet({ phase: "none", userCode: "", qr: [], claimable: false }) }
    function gatewayDecide(result) {
        if (result === "approved") gwSet({ phase: "approved", paired: true, userCode: "", qr: [], claimable: false })
        else gwSet({ phase: result, userCode: "", qr: [], claimable: false })
    }
    function gatewayClaim(code) {
        if (code.toUpperCase().replace(/-/g, "") === "ABCDEFGHJK") gwSet({ phase: "approved", paired: true, canApprove: true, userCode: "", qr: [], claimable: false, message: "" })
        else gwSet({ message: qsTr("That claim code is wrong, used or expired.") })
    }
    // Devices (canApprove): rows like the gateway's. gatewayDeny/gatewayRevoke act on them; revoking this device is refused.
    function gatewayRefreshDevices() {
        if (!gw.canApprove) return
        gwSet({ devicesLoaded: true, pending: gw.pending.length || gw.devicesLoaded ? gw.pending : [
                    { deviceId: "dev_req1", name: "Oriel on kitchen-pc", platform: "linux", appVersion: "1", fingerprint: "AAAA-BBBB-CCCC-DDDD-EEEE", status: "pending", canApprove: false }],
                devices: gw.devices.length || gw.devicesLoaded ? gw.devices : [
                    { deviceId: "dev_mock1", name: "Oriel on this phone", platform: "android", appVersion: "1", fingerprint: "E94A-16C0-30A4-2E35-7427", status: "approved", canApprove: true, lastSeen: 1790000000, self: true },
                    { deviceId: "dev_old1", name: "Oriel on old-laptop", platform: "linux", appVersion: "1", fingerprint: "1111-2222-3333-4444-5555", status: "approved", canApprove: false, lastSeen: 1780000000 }] })
    }
    function gatewayDeny(id) {
        gwSet({ pending: gw.pending.filter(function (p) { return p.deviceId !== id }), devicesMessage: qsTr("Request denied.") })
    }
    function gatewayRevoke(id) {
        if (id === gw.deviceId || id === "dev_mock1") { gwSet({ devicesMessage: qsTr("A device cannot revoke itself. Ask the owner, or use Disconnect this device.") }); return }
        gwSet({ devices: gw.devices.map(function (d) { if (d.deviceId !== id) return d; var n = {}; for (var k in d) n[k] = d[k]; n.status = "revoked"; n.canApprove = false; return n }),
                devicesMessage: qsTr("Device revoked.") })
    }
    function gatewayRetry() { }
    function gatewayForget() { gwSet({ phase: "none", paired: false, canApprove: false, url: "", message: "", pending: [], devices: [], devicesLoaded: false, devicesMessage: "" }) }
    function gatewayApprove(link, code) {
        if (code.toUpperCase().replace(/[^A-Z0-9]/g, "") === "ABCD2F7K") gwSet({ approveOk: true, approveMessage: qsTr("Approved.") })
        else gwSet({ approveOk: false, approveMessage: qsTr("That code does not match. Check it on the other device.") })
    }

    // Invites (GatewayManager::inviteJson): the token "bad..." is refused, anything else waits for the owner; tests move it on with inviteSet().
    property var inviteCalls: []
    property int refetchCalls: 0
    function inviteSet(step, message, extra) {
        var i = { active: true, step: step, user: "chuck", message: message || "", fingerprint: "E94A-16C0-30A4-2E35-7427", secondsLeft: 86000, canRetry: step === "retry" }
        for (var k in (extra || {})) i[k] = extra[k]
        gwSet({ invite: i, paired: step !== "redeeming" && step !== "waiting" && step !== "failed" && step !== "none", url: i.url || gw.url })
    }
    function gatewayRedeemInvite(url, token, password) {
        inviteCalls = inviteCalls.concat([{ url: url, token: token, password: password }])
        if (token.indexOf("bad") === 0) inviteSet("failed", qsTr("That invite is wrong, already used or has expired. Ask the owner for a new one."))
        else inviteSet("waiting", "")
    }
    function gatewayInvitePassword(password) { inviteCalls = inviteCalls.concat([{ password: password }]); inviteSet("finishing", "") }
    function gatewayInviteRetry() { inviteSet("finishing", "") }
    // the invite is over: the account exists; the page signs in with what the person chose
    function inviteDone(password) { var o = gw; gwSet({ invite: undefined, paired: true, phase: "approved" }); login(gw.url, "chuck", password) }
    function gatewayRefetchCredentials() { refetchCalls++; gwSet({ cred: { busy: false, ok: true, message: qsTr("Ebook sync login fetched from your server.") } }) }

    // Step 1 of the phone sign-in (Session::probeServer): "down" in the address is unreachable, "gw" a gateway (pairing starts at once),
    // "bare" a refusal that is not a gateway, "html" something that is not Audiobookshelf, anything else a direct server. Tests can
    // also set the result with probeSet().
    property string probeJson: JSON.stringify({ state: "idle", address: "", host: "", origin: "", message: "" })
    signal probeChanged()
    property int probeCalls: 0
    function probeSet(state, address, message) {
        var host = (address || "").replace(/^[a-z]+:\/\//i, "").replace(/\/.*$/, "")
        probeJson = JSON.stringify({ state: state, address: address || "", host: host, origin: "https://" + host, message: message || "" })
        probeChanged()
    }
    function probeReset() { probeTimer.stop(); probeSet("idle", "", "") }
    function probeServer(typed) {
        probeCalls++
        var t = typed.trim()
        if (t === "") { probeSet("unreachable", "", qsTr("Enter the address of your server.")); return }
        probeTimer.addr = /^[a-z]+:\/\//i.test(t) ? t : "https://" + t
        probeSet("checking", probeTimer.addr, "")
        probeTimer.restart()
    }
    property Timer probeTimer: Timer {
        property string addr
        interval: 400
        onTriggered: {
            var host = addr.replace(/^[a-z]+:\/\//i, "").replace(/\/.*$/, "")
            if (addr.indexOf("down") >= 0) s.probeSet("unreachable", addr, qsTr("Can’t reach %1. The server cannot be reached. Check the address and your connection.").arg(host))
            else if (addr.indexOf("bare") >= 0) s.probeSet("refused", addr, qsTr("%1 answered “not authorised” (HTTP 401), but it is not an Audiobookshelf server or an Oriel gateway. A proxy or a sign-in page may be in front of it.").arg(host))
            else if (addr.indexOf("html") >= 0) s.probeSet("notabs", addr, qsTr("Something answered at this address, but it does not look like an Audiobookshelf server."))
            else if (addr.indexOf("gw") >= 0) { s.probeSet("gateway", addr, ""); s.gatewayRequestAccess("https://" + host) }
            else s.probeSet("direct", addr, "")
        }
    }

    property bool multiLibrary: false          // the real test server has one library
    property string currentLibraryId: "books"
    property ListModel libraries: ListModel {}  // roles: id name
    onMultiLibraryChanged: {
        libraries.clear()
        libraries.append({ id: "books", name: qsTr("Books") })
        if (multiLibrary) libraries.append({ id: "audio-dramas", name: qsTr("Audio Dramas") })
    }
    Component.onCompleted: multiLibraryChanged()
    function selectLibrary(id) { currentLibraryId = id }

    function login(url, user, pass) {
        error = ""; busy = true
        pending.url = url; pending.user = user; pending.pass = pass
        pending.restart()
    }
    function logout() { loggedIn = false; error = "" }
    function restore() {}
    property int cancelRestoreCalls: 0
    // "Sign in" on the restore splash: the restore is dropped and the form is usable
    function cancelRestore() { cancelRestoreCalls++; busy = false; ready = true }

    property Timer pending: Timer {
        property string url; property string user; property string pass
        interval: 700
        onTriggered: {
            s.busy = false
            if (url.indexOf("down") >= 0)
                s.error = qsTr("Can’t reach %1. Check the address and your network connection.").arg(url)
            else if (pass === "wrong")
                s.error = qsTr("The server rejected that username or password.")
            else { s.serverUrl = url; s.username = user; s.loggedIn = true }
        }
    }
}
