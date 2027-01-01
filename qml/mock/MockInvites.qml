// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::InviteIntake (src/app/invite_intake.*): a small JS version of the same parsing rules (src/api/invite_link.cpp).
QtObject {
    id: inv
    property bool pending: false
    property string gateway: ""
    property string token: ""
    property bool isCode: false
    property string error: ""
    signal received()
    property var submitted: []
    function clear() { pending = false; gateway = ""; token = ""; isCode = false; error = "" }
    function fail(msg) { pending = false; gateway = ""; token = ""; isCode = false; error = msg; return false }
    function submit(text, address) {
        var t = (text || "").trim()
        submitted.push(t)
        var bad = qsTr("That is not an Oriel invite. Paste the whole link the owner sent, or type the code with the server address.")
        if (!t.length) return fail(qsTr("Paste the invite link, or type the invite code."))
        var m = /^https:\/\/([^\/:?#]+)(:\d+)?\/i\/([A-Za-z0-9_-]{8,64})\/?(\?.*)?$/.exec(t)
        var gw = "", tok = "", code = false
        if (m) { gw = "https://" + m[1] + (m[2] || ""); tok = m[3] }
        else if ((m = /^oriel:\/\/invite\?u=([^&]+)&t=([A-Za-z0-9_-]{8,64})$/i.exec(t))) { gw = decodeURIComponent(m[1]).replace(/\/+$/, ""); tok = m[2] }
        else if (/^oriel:\/\//i.test(t) || /^https?:\/\//i.test(t)) return fail(bad)
        else {
            var a = (address || "").trim().replace(/^(https?:\/\/)?/, "https://").replace(/\/+$/, "")
            var c = t.toUpperCase().replace(/[- ]/g, "")
            if (/^[A-Z0-9]{8}$/.test(c) && /^[A-Za-z0-9]{4}[- ]?[A-Za-z0-9]{4}$/.test(t)) { tok = c.slice(0, 4) + "-" + c.slice(4); code = true }
            else if (/^[A-Za-z0-9_-]{9,64}$/.test(t)) tok = t
            else return fail(bad)
            if (!(address || "").trim().length) return fail(qsTr("Enter the server address first, then the invite code."))
            gw = a
        }
        if ((address || "").trim().length) {
            var want = (address || "").trim().replace(/^(https?:\/\/)?/, "").replace(/\/+$/, "").toLowerCase()
            if (gw.replace(/^https?:\/\//, "").toLowerCase() !== want)
                return fail(qsTr("This invite is for a different server than the address you entered. Clear the address, or ask for the right invite."))
        }
        pending = true; gateway = gw; token = tok; isCode = code; error = ""
        return true
    }
    // a link the system opened the app with
    function deliver(text) { submit(text, ""); received() }
}
