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

    property bool multiLibrary: false           // the real test server has one library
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
