// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Sign in on a phone (android-design.md 4.1): address, user, password, Sign In. Same rules and the same four errors as
// views/LoginView.qml, adapted for touch: labels above full-width 56 dp fields, URL input hints and no auto-capitalisation,
// a line under the address when it starts with http://, and the form scrolls above the on-screen keyboard.
Rectangle {
    id: root
    property QtObject session
    color: Theme.window

    property alias serverText: urlField.text
    property alias userText: userField.text
    property alias passText: passField.text
    property string localError: ""
    readonly property string shownError: localError.length ? localError : (session ? session.error : "")
    readonly property bool plainHttp: httpWarn.plainHttp
    // The restore splash gave up (escape or ceiling) while the saved sign-in is still being read: the session is busy, but the form
    // must work, or the escape leads nowhere. Once the user presses Sign In the busy state is theirs again (R3U-9).
    property bool restoreGaveUp: false
    property string note: ""             // why this page is showing (the restore gave up); shown above the title, inside the scrolling form
    property bool submitted: false
    readonly property bool busy: session ? (session.busy && (!restoreGaveUp || submitted)) : false
    Connections { target: root.session; ignoreUnknownSignals: true; function onBusyChanged() { if (!root.session.busy) root.submitted = false } }

    // How much of this page the on-screen keyboard covers (screen coordinates on both sides, so it is also right when
    // the system already resized the window). Test hook: tests set keyboardRectOverride ({y, height}) and imVisibleOverride.
    property var keyboardRectOverride: null
    property var imVisibleOverride: null
    // An input method that reports itself visible with a stale or bogus rectangle (seen after Sign Out and after the UI
    // process restarts, when Android shows the IME switcher but no keys) used to squeeze the form to nothing and leave a
    // blank page. The overlap is therefore ignored when the rectangle is empty and never takes more than 55% of the page,
    // so the form and its focused field always stay on screen.
    readonly property real keyboardOverlap: {
        var vis = imVisibleOverride !== null ? imVisibleOverride : Qt.inputMethod.visible
        if (!vis) return 0
        var rect = keyboardRectOverride ? keyboardRectOverride : Qt.inputMethod.keyboardRectangle
        if (!(rect.height > 0)) return 0
        var bottom = root.mapToGlobal(0, root.height).y
        return Math.min(root.height * 0.55, Math.max(0, bottom - rect.y))
    }

    function submit() {
        var url = urlField.text.trim()
        localError = ""
        if (!url.length) { localError = qsTr("Enter the address of your server."); urlField.forceActiveFocus(); return }
        if (!userField.text.trim().length) { localError = qsTr("Enter your username."); userField.forceActiveFocus(); return }
        if (!passField.text.length) { localError = qsTr("Enter your password."); passField.forceActiveFocus(); return }
        if (!access.commitIfFilled()) { access.open(); return }   // a token typed in the Remote access section is saved first
        releaseInput()
        submitted = true
        session.login(url, userField.text.trim(), passField.text)
        // Session normalises the address (adds https://, drops a trailing slash); show what it kept
        if (session.serverUrl.length) urlField.text = session.serverUrl
    }
    // Drops the focus from the text fields and hides the keyboard. A field that keeps (or is given) the focus while the page
    // is not on screen made Android show the keyboard over Home right after signing in.
    function releaseInput() {
        if (urlField.activeFocus || userField.activeFocus || passField.activeFocus) root.forceActiveFocus()
        Qt.inputMethod.hide()
    }
    function fill() {
        passField.text = ""; localError = ""
        if (!session) return
        urlField.text = session.serverUrl
        userField.text = session.username
        focusLater.restart()
    }
    // The first field takes the focus (and the keyboard) once the page has been up for a moment, the core's answer about the
    // saved session is in (session.ready; mocks and the desktop have no such property) and it is still showing. At launch
    // this page is up for a while before a saved session is restored; a keyboard raised for it stayed on screen over Home
    // afterwards (Android ignores a hide that follows a show it has not finished).
    Timer {
        id: focusLater
        interval: 900
        repeat: true
        onTriggered: {
            if (!root.visible || !root.session) { stop(); return }
            if (root.session.ready === false) return            // keep waiting for the core
            stop()
            // the session may have filled in its address and user name since fill() ran (it restores from the settings)
            if (!urlField.text.length) urlField.text = root.session.serverUrl
            if (!userField.text.length) userField.text = root.session.username
            var first = urlField.text.length ? (userField.text.length ? passField : userField) : urlField
            first.forceActiveFocus()
        }
    }
    onVisibleChanged: if (visible) fill(); else { focusLater.stop(); passField.text = ""; releaseInput() }
    // The saved address and user name can arrive after the page is up (the core is still restoring, or its state reaches this UI
    // process late). Fill a field that is still empty whenever they do; what the user typed is never replaced.
    Connections {
        target: root.session
        ignoreUnknownSignals: true
        function onServerUrlChanged() { if (root.visible && !urlField.text.length && root.session.serverUrl) urlField.text = root.session.serverUrl }
        function onUsernameChanged() { if (root.visible && !userField.text.length && root.session.username) userField.text = root.session.username }
        function onChanged() { onServerUrlChanged(); onUsernameChanged() }   // C++ Session and RemoteSession notify with changed()
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.bottomMargin: root.keyboardOverlap
        contentWidth: width
        contentHeight: Math.max(height, form.implicitHeight + form.y + 24)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height
        function ensureVisible(item) {
            var p = item.mapToItem(contentItem, 0, 0)
            if (p.y < contentY + 8) contentY = Math.max(0, p.y - 24)
            else if (p.y + item.height > contentY + height - 8) contentY = Math.min(contentHeight - height, p.y + item.height - height + 24)
        }
        // the keyboard needs a moment to appear; then keep the focused field above it
        Timer { id: reveal; interval: 250; property Item target; onTriggered: if (target) flick.ensureVisible(target) }
        function reveal(item) { reveal.target = item; reveal.restart() }
        Connections { target: root; function onKeyboardOverlapChanged() { if (root.Window.activeFocusItem) reveal.restart() } }

        ColumnLayout {
            id: form
            width: Math.min(460, flick.width - 2 * Theme.gutter - Theme.safeLeft - Theme.safeRight)
            x: (flick.width - width) / 2
            y: Math.max(Theme.safeTop + 24, (flick.height - implicitHeight) / 3)
            spacing: 12

            Label {
                objectName: "restoreGaveUpNote"
                visible: root.note.length > 0
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.note
                wrapMode: Text.Wrap
                color: Theme.secondaryText
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Connect to your server")
                font.pointSize: Theme.titlePt
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                color: Theme.text
                Accessible.role: Accessible.Heading
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: qsTr("Sign in to the server that holds your audiobooks. Your password is only sent to that address.")
                color: Theme.secondaryText
                wrapMode: Text.Wrap
            }

            component FieldLabel: Label { Layout.topMargin: 4; color: Theme.text; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; Accessible.ignored: true }

            FieldLabel { text: qsTr("Server address") }
            TextField {
                id: urlField
                Layout.fillWidth: true; Layout.minimumHeight: 56
                placeholderText: "https://books.example.com"
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                EnterKey.type: Qt.EnterKeyNext
                enabled: !root.busy
                Accessible.name: qsTr("Server address")
                onAccepted: userField.forceActiveFocus()
                onActiveFocusChanged: if (activeFocus) flick.reveal(urlField)
            }
            PlainHttpWarning { id: httpWarn; address: urlField.text; touch: true }

            FieldLabel { text: qsTr("Username") }
            TextField {
                id: userField
                Layout.fillWidth: true; Layout.minimumHeight: 56
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                EnterKey.type: Qt.EnterKeyNext
                enabled: !root.busy
                Accessible.name: qsTr("Username")
                onAccepted: passField.forceActiveFocus()
                onActiveFocusChanged: if (activeFocus) flick.reveal(userField)
            }
            FieldLabel { text: qsTr("Password") }
            TextField {
                id: passField
                Layout.fillWidth: true; Layout.minimumHeight: 56
                echoMode: TextInput.Password
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                EnterKey.type: Qt.EnterKeyGo
                enabled: !root.busy
                Accessible.name: qsTr("Password")
                onAccepted: root.submit()
                onActiveFocusChanged: if (activeFocus) flick.reveal(passField)
            }

            RemoteAccessForm { id: access; Layout.fillWidth: true; session: root.session; collapsible: true; touch: true; serverText: root.serverText }
            GatewayApprovedCue {
                session: root.session; touch: true
                fieldsFilled: urlField.text.trim().length > 0 && userField.text.trim().length > 0 && passField.text.length > 0
                onAutoSignIn: root.submit()
            }
            RemoteAccessBanner { id: gwBanner; session: root.session; touch: true; suppress: root.shownError === gwBanner.message; actionText: qsTr("Show"); onOpenRequested: access.open() }

            // Inline error: text plus a bordered box, never colour alone.
            Rectangle {
                Layout.fillWidth: true
                visible: root.shownError.length > 0
                implicitHeight: errText.implicitHeight + 16
                radius: 8
                color: Qt.alpha(Theme.error, 0.10)
                border.width: 1
                border.color: Qt.alpha(Theme.error, 0.55)
                Accessible.role: Accessible.AlertMessage
                Accessible.name: root.shownError
                Label {
                    textFormat: Text.PlainText
                    id: errText
                    anchors.fill: parent; anchors.margins: 8
                    text: root.shownError
                    color: Theme.error
                    wrapMode: Text.Wrap
                }
            }

            PrimaryButton {
                id: signIn
                Layout.fillWidth: true; Layout.topMargin: 8; Layout.minimumHeight: 56
                text: root.busy ? qsTr("Connecting…") : qsTr("Sign In")
                highlighted: true
                enabled: !root.busy
                font.weight: Font.DemiBold
                Accessible.name: root.busy ? qsTr("Connecting") : qsTr("Sign in")
                onClicked: root.submit()
            }
            Item { Layout.preferredHeight: 8 }
        }
    }
}
