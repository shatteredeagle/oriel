// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Sign-in form. Talks only to Session: login(url, user, pass), error, busy.
Rectangle {
    id: root
    property QtObject session
    color: Theme.window

    property alias serverText: urlField.text
    property alias userText: userField.text
    property alias passText: passField.text
    property string localError: ""
    // The restore splash gave up (escape or ceiling) while the saved sign-in is still being read: the session is busy, but the form
    // must work, or the escape leads nowhere. Once the user presses Sign In the busy state is theirs again (R3U-9).
    property bool restoreGaveUp: false
    property bool submitted: false
    readonly property bool busy: session ? (session.busy && (!restoreGaveUp || submitted)) : false
    Connections { target: root.session; ignoreUnknownSignals: true; function onBusyChanged() { if (!root.session.busy) root.submitted = false } }
    readonly property string shownError: localError.length ? localError : (session ? session.error : "")

    function submit() {
        var url = urlField.text.trim()
        localError = ""
        if (!url.length) { localError = qsTr("Enter the address of your server."); urlField.forceActiveFocus(); return }
        if (!userField.text.trim().length) { localError = qsTr("Enter your username."); userField.forceActiveFocus(); return }
        if (!passField.text.length) { localError = qsTr("Enter your password."); passField.forceActiveFocus(); return }
        if (!access.commitIfFilled()) { access.open(); return }   // a token typed in the Remote access section is saved first
        submitted = true
        session.login(url, userField.text.trim(), passField.text)
        // Session normalises the address (adds https://, drops a trailing slash); show what it kept
        if (session.serverUrl.length) urlField.text = session.serverUrl
    }
    function fill() {
        passField.text = ""; localError = ""
        urlField.text = session.serverUrl;
        userField.text = session.username;
        (session.serverUrl.length ? (session.username.length ? passField : userField) : urlField).forceActiveFocus()
    }
    Component.onCompleted: fill()
    onVisibleChanged: if (visible) fill()
    // The saved address and user name may arrive after the form is up: fill a field that is still empty, never replace typing.
    Connections {
        target: root.session
        ignoreUnknownSignals: true
        function onServerUrlChanged() { if (root.visible && !urlField.text.length && root.session.serverUrl) urlField.text = root.session.serverUrl }
        function onUsernameChanged() { if (root.visible && !userField.text.length && root.session.username) userField.text = root.session.username }
        function onChanged() { onServerUrlChanged(); onUsernameChanged() }   // C++ Session and RemoteSession notify with changed()
    }

    // While a gateway request starts or waits for the owner, the status line in "Remote access" speaks: the banner and the
    // "needs the owner's approval" error would repeat it (three coloured boxes at once, R3U-13).
    readonly property bool gwWaiting: ["starting", "waiting"].indexOf(gwBanner.gw.phase) >= 0 && localError.length === 0

    // The form scrolls: with a request waiting it is taller than the default window (R3U-13).
    Flickable {
        id: scroller
        objectName: "loginScroller"
        anchors.fill: parent
        contentWidth: width
        contentHeight: Math.max(height, form.implicitHeight + 48)
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: Flickable.VerticalFlick
        ScrollBar.vertical: ScrollBar { }

    ColumnLayout {
        id: form
        x: (scroller.width - width) / 2
        y: Math.max(24, (scroller.height - implicitHeight) / 2)
        width: Math.min(460, root.width - 48)
        spacing: 16
        // keep the field being typed in on screen
        Connections {
            target: root.Window.window
            function onActiveFocusItemChanged() {
                var it = root.Window.window.activeFocusItem
                if (!it || !form.contains(form.mapFromItem(it, 0, 0))) return
                var y = scroller.contentItem.mapFromItem(it, 0, 0).y
                if (y < scroller.contentY) scroller.contentY = Math.max(0, y - 16)
                else if (y + it.height > scroller.contentY + scroller.height) scroller.contentY = Math.min(scroller.contentHeight - scroller.height, y + it.height + 16 - scroller.height)
            }
        }

        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Connect to your server")
            font.pointSize: Theme.titlePt
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: qsTr("Sign in to the server that holds your audiobooks. Your password is only sent to that address.")
            color: Theme.secondaryText
            wrapMode: Text.Wrap
        }

        // Desktop-style form: right-aligned labels beside the fields.
        GridLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            columns: root.width < 520 ? 1 : 2
            columnSpacing: 12
            rowSpacing: 10

            Label { textFormat: Text.PlainText; text: qsTr("Server"); Layout.alignment: Qt.AlignRight | Qt.AlignVCenter; Layout.minimumWidth: 70; horizontalAlignment: Text.AlignRight; visible: parent.columns === 2 }
            TextField {
                id: urlField
                Layout.fillWidth: true
                placeholderText: "https://books.example.com"
                inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
                enabled: !root.busy
                selectByMouse: true
                Accessible.name: qsTr("Server address")
                onAccepted: userField.forceActiveFocus()
            }
            Label { textFormat: Text.PlainText; text: qsTr("Username"); Layout.alignment: Qt.AlignRight | Qt.AlignVCenter; Layout.minimumWidth: 70; horizontalAlignment: Text.AlignRight; visible: parent.columns === 2 }
            TextField {
                id: userField
                Layout.fillWidth: true
                placeholderText: parent.columns === 1 ? qsTr("Username") : ""
                enabled: !root.busy
                selectByMouse: true
                inputMethodHints: Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("Username")
                onAccepted: passField.forceActiveFocus()
            }
            Label { textFormat: Text.PlainText; text: qsTr("Password"); Layout.alignment: Qt.AlignRight | Qt.AlignVCenter; Layout.minimumWidth: 70; horizontalAlignment: Text.AlignRight; visible: parent.columns === 2 }
            TextField {
                id: passField
                Layout.fillWidth: true
                placeholderText: parent.columns === 1 ? qsTr("Password") : ""
                echoMode: TextInput.Password
                enabled: !root.busy
                Accessible.name: qsTr("Password")
                onAccepted: root.submit()
            }
        }

        PlainHttpWarning { address: urlField.text }
        RemoteAccessForm { id: access; Layout.fillWidth: true; session: root.session; collapsible: true; serverText: root.serverText }
        GatewayApprovedCue {
            session: root.session
            fieldsFilled: urlField.text.trim().length > 0 && userField.text.trim().length > 0 && passField.text.length > 0
            onAutoSignIn: root.submit()
        }
        // not suppressed when a gateway error shows: only when the error is word for word the banner's sentence
        RemoteAccessBanner { id: gwBanner; session: root.session; suppress: root.shownError === gwBanner.message || root.gwWaiting; actionText: qsTr("Show"); onOpenRequested: access.open() }

        // Inline error: text plus a bordered box, never colour alone.
        Rectangle {
            Layout.fillWidth: true
            visible: root.shownError.length > 0 && !root.gwWaiting
            implicitHeight: errText.implicitHeight + 16
            radius: 5
            color: Qt.alpha(Theme.error, 0.10)
            border.width: 1
            border.color: Qt.alpha(Theme.error, 0.55)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.shownError
            Label {
                textFormat: Text.PlainText
                id: errText
                anchors.fill: parent
                anchors.margins: 8
                text: root.shownError
                color: Theme.error
                wrapMode: Text.Wrap
            }
        }

        RowLayout {
            Layout.fillWidth: true
            BusyIndicator { running: root.busy; visible: running; implicitWidth: 22; implicitHeight: 22 }
            Label { textFormat: Text.PlainText; visible: root.busy; text: qsTr("Connecting\u2026"); color: Theme.secondaryText }
            Item { Layout.fillWidth: true }
            Button {
                text: qsTr("Sign In")
                highlighted: true
                enabled: !root.busy
                onClicked: root.submit()
                Accessible.name: qsTr("Sign in")
            }
        }
    }
    }
}
