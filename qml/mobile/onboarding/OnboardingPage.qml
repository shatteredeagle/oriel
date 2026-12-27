// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// SKETCH (phase 1, not wired): the phone sign-in as three short steps, one thing per screen. Does not replace LoginPage.qml.
//   1 Server  ->  2 Connect and approve (direct: a "Connected" moment; gateway: pairing code)  ->  3 Sign in.
// Everything it shows and does goes through `flow` (qml/mock/MockOnboarding.qml in the sketch). Back is on every step.
Rectangle {
    id: root
    property QtObject flow
    color: Theme.window

    readonly property bool plainHttp: httpWarn.plainHttp
    readonly property int step: flow ? flow.step : 1
    readonly property bool gateway: flow ? flow.probe === "gateway" : false
    function mmss(s) { var m = Math.floor(s / 60), r = s % 60; return m + ":" + (r < 10 ? "0" : "") + r }
    function spaced(code) { return (code || "").split("").join(" ") }

    component Heading: Label {
        textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap
        font.pointSize: Theme.titlePt; font.weight: Font.DemiBold; color: Theme.text
        Accessible.role: Accessible.Heading
    }
    component Body: Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText }
    component FieldLabel: Label { Layout.topMargin: 4; color: Theme.text; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; Accessible.ignored: true }
    // text plus a bordered box, never colour alone; announced as an alert when it appears or changes
    component Notice: Rectangle {
        id: notice
        property string message
        property bool bad: false
        Layout.fillWidth: true
        visible: message.length > 0
        implicitHeight: noticeText.implicitHeight + 16
        radius: 8
        color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.10)
        border.width: 1
        border.color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.55)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: message
        Label { id: noticeText; textFormat: Text.PlainText; anchors.fill: parent; anchors.margins: 8; text: notice.message; wrapMode: Text.Wrap
                color: notice.bad ? Theme.error : Theme.text; Accessible.ignored: true }
    }
    component Action: PrimaryButton {
        Layout.fillWidth: true; Layout.minimumHeight: 56; Layout.topMargin: 8
        font.weight: Font.DemiBold
    }
    component Quiet: Button {
        Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
    }

    // ------------------------------------------------------------------ header: Back, "1 of 3", progress
    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: Theme.safeTop }
        height: 4 + Theme.touchMin + 2 + 4 + 12
        readonly property real w: Math.min(460, root.width - 2 * Theme.gutter - Theme.safeLeft - Theme.safeRight)
        Button {
            id: backBtn
            x: (root.width - header.w) / 2 - 8; y: 4
            visible: root.step > 1 || (!!root.flow && root.flow.canLeave)
            implicitWidth: Math.max(Theme.touchMin, implicitContentWidth + 24)
            implicitHeight: Theme.touchMin
            flat: true
            text: qsTr("Back")
            Accessible.name: root.step === 3 ? qsTr("Back to step 2, connect") : root.step === 2 ? qsTr("Back to step 1, change the server") : qsTr("Back, leave sign in")
            onClicked: root.flow.back()
        }
        Label {
            textFormat: Text.PlainText
            x: (root.width + header.w) / 2 - width; y: 4; height: Theme.touchMin
            verticalAlignment: Text.AlignVCenter
            color: Theme.secondaryText
            text: qsTr("%1 of 3").arg(root.step)
            Accessible.name: qsTr("Step %1 of 3").arg(root.step)
        }
        Row {
            x: (root.width - header.w) / 2; y: 4 + Theme.touchMin + 2
            width: header.w; spacing: 6
            Repeater {
                model: 3
                Rectangle { width: (header.w - 12) / 3; height: 4; radius: 2; color: index < root.step ? Theme.highlight : Theme.separator; Accessible.ignored: true }
            }
        }
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom }
        contentWidth: width
        contentHeight: Math.max(height, col.implicitHeight + 32 + Theme.safeBottom)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height

        ColumnLayout {
            id: col
            width: header.w
            x: (flick.width - width) / 2
            y: 16
            spacing: 12

            // ========================================================== step 1: server
            ColumnLayout {
                visible: root.step === 1
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Where is your server?") }
                Body { text: qsTr("Enter the address you use in a browser. Oriel checks it before you sign in.") }
                FieldLabel { text: qsTr("Server address") }
                TextField {
                    id: urlField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    text: root.flow ? root.flow.serverText : ""
                    onTextChanged: if (root.flow && root.flow.serverText !== text) root.flow.serverText = text
                    placeholderText: "https://books.example.com"
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                    EnterKey.type: Qt.EnterKeyGo
                    enabled: !!root.flow && root.flow.probe !== "checking"
                    Accessible.name: qsTr("Server address")
                    Accessible.description: qsTr("For example books.example.com. https is added if you leave it out.")
                    onAccepted: root.flow.checkServer()
                }
                Body { font.pointSize: Theme.smallPt; text: qsTr("For example books.example.com. If you leave out https://, Oriel adds it. If your server lives under a path, include it, for example example.com/audiobookshelf.") }
                PlainHttpWarning { id: httpWarn; address: urlField.text; touch: true }
                Notice { bad: true; message: root.flow.probe === "unreachable" ? root.flow.probeError : "" }
                Body {
                    visible: root.flow.probe === "unreachable"
                    font.pointSize: Theme.smallPt
                    text: qsTr("Check the spelling, that your phone is online, and that the server is running.")
                }
                Notice { message: root.flow.probe === "checking" ? qsTr("Checking the address…") : "" }
                Action {
                    text: root.flow.probe === "checking" ? qsTr("Checking…") : qsTr("Continue")
                    enabled: root.flow.probe !== "checking"
                    Accessible.name: root.flow.probe === "checking" ? qsTr("Checking the address") : qsTr("Continue: check this address")
                    onClicked: root.flow.checkServer()
                }
                Quiet {
                    text: qsTr("Advanced: Cloudflare Access token")
                    Accessible.name: qsTr("Advanced: set a Cloudflare Access token for this server")
                    Accessible.description: qsTr("Only for servers behind Cloudflare Access with a service token")
                }
            }

            // ========================================================== step 2, direct server: the "Connected" moment
            ColumnLayout {
                visible: root.step === 2 && !root.gateway
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Connected") }
                Notice { message: qsTr("Connected to %1").arg(root.flow.host) }
                Body { text: qsTr("This is an Audiobookshelf server. Next you sign in with your account.") }
                Action { text: qsTr("Continue"); Accessible.name: qsTr("Continue to sign in"); onClicked: root.flow.continueFromConnected() }
                Quiet { text: qsTr("Change server"); Accessible.name: qsTr("Change server: go back and enter another address"); onClicked: root.flow.changeServer() }
            }

            // ========================================================== step 2, gateway: pairing
            ColumnLayout {
                id: gwCol
                visible: root.step === 2 && root.gateway
                Layout.fillWidth: true; spacing: 12
                readonly property string ph: root.flow.gwPhase
                readonly property bool live: ph === "waiting" || ph === "starting"
                Heading {
                    text: gwCol.ph === "approved" ? qsTr("Approved")
                        : gwCol.ph === "denied" ? qsTr("Request denied")
                        : gwCol.ph === "expired" ? qsTr("The code ran out")
                        : qsTr("Get this device approved")
                }
                Body {
                    visible: gwCol.live || gwCol.ph === "offline"
                    text: qsTr("This server sits behind an Oriel gateway. Its owner has to approve each new device once. Nothing is sent to the server until then.")
                }
                Notice {
                    message: gwCol.ph === "starting" ? qsTr("Contacting the gateway…")
                           : gwCol.ph === "waiting" ? qsTr("Waiting for approval. Oriel checks by itself and moves on as soon as the owner approves.")
                           : gwCol.ph === "approved" ? qsTr("Approved. This device is connected through the gateway.")
                           : gwCol.ph === "denied" ? qsTr("The owner denied this request.")
                           : gwCol.ph === "expired" ? qsTr("The code expired before it was approved.")
                           : gwCol.ph === "offline" ? qsTr("The gateway cannot be reached right now. Oriel tries again by itself.") : ""
                    bad: gwCol.ph === "denied" || gwCol.ph === "expired" || gwCol.ph === "offline"
                }
                // waiting: what to tell the owner, the code, the fingerprint
                ColumnLayout {
                    visible: gwCol.ph === "waiting"
                    Layout.fillWidth: true; spacing: 8
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.text; font.weight: Font.DemiBold
                            text: qsTr("What to do"); Accessible.role: Accessible.Heading }
                    Body { text: qsTr("1. Send the owner this code.") }
                    Body { text: qsTr("2. The owner checks that the key fingerprint below matches, then approves the device on the gateway admin page, or in Settings, Devices on a device that is already approved.") }
                    Rectangle {
                        Layout.fillWidth: true; implicitHeight: codeCol.implicitHeight + 24; radius: 8
                        color: Theme.surface; border.width: 1; border.color: Theme.separator
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Pairing code") + ": " + root.spaced((root.flow.userCode || "").replace("-", " dash ")) + ". " + qsTr("Expires in %1").arg(root.mmss(root.flow.secondsLeft))
                        ColumnLayout {
                            id: codeCol
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                            spacing: 4
                            Label { textFormat: Text.PlainText; text: qsTr("Pairing code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; text: root.flow.userCode; font.pointSize: Theme.basePt * 2; font.weight: Font.Bold; font.family: "monospace"
                                    color: Theme.text; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.topMargin: 4; text: qsTr("Key fingerprint of this device"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: root.flow.fingerprint; font.family: "monospace"; wrapMode: Text.WrapAnywhere
                                    color: Theme.text; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.topMargin: 4; text: qsTr("Expires in %1").arg(root.mmss(root.flow.secondsLeft)); color: Theme.secondaryText; Accessible.ignored: true }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        Button { Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin; text: qsTr("Copy code")
                                 Accessible.name: qsTr("Copy the pairing code"); onClicked: root.flow.copyCode() }
                        Button { Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin; text: qsTr("Share code")
                                 Accessible.name: qsTr("Share the pairing code with the owner"); onClicked: root.flow.shareCode() }
                    }
                    Notice { message: root.flow.copied ? qsTr("Code copied.") : "" }
                    Quiet {
                        text: qsTr("First device? Use the owner's claim code")
                        Accessible.name: qsTr("First device: enter the owner's one-time claim code")
                        onClicked: root.flow.claimOpen = !root.flow.claimOpen
                    }
                    TextField {
                        visible: root.flow.claimOpen
                        Layout.fillWidth: true; Layout.minimumHeight: 56
                        placeholderText: qsTr("Claim code, for example ABCDE-FGHJK")
                        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                        Accessible.name: qsTr("One-time claim code")
                    }
                }
                Body { visible: gwCol.ph === "denied"; text: qsTr("Ask the owner why, and check that this is the right server. You can send a new request.") }
                Body { visible: gwCol.ph === "expired"; text: qsTr("A code lasts 10 minutes. Get a new one and send it to the owner again.") }
                Action {
                    visible: gwCol.ph === "approved"
                    text: qsTr("Continue")
                    Accessible.name: qsTr("Continue to sign in")
                    onClicked: root.flow.continueFromConnected()
                }
                Action {
                    visible: gwCol.ph === "denied" || gwCol.ph === "expired" || gwCol.ph === "offline"
                    text: gwCol.ph === "expired" ? qsTr("Get a new code") : gwCol.ph === "offline" ? qsTr("Try again") : qsTr("Request access again")
                    Accessible.name: gwCol.ph === "expired" ? qsTr("Get a new pairing code") : gwCol.ph === "offline" ? qsTr("Try again: contact the gateway now") : qsTr("Request access again")
                    onClicked: root.flow.requestAccess()
                }
                Quiet {
                    visible: gwCol.ph !== "approved"
                    text: gwCol.ph === "waiting" ? qsTr("Cancel and change server") : qsTr("Change server")
                    Accessible.name: gwCol.ph === "waiting" ? qsTr("Cancel this request and enter another server address") : qsTr("Change server: go back and enter another address")
                    onClicked: root.flow.changeServer()
                }
            }

            // ========================================================== step 3: sign in
            ColumnLayout {
                visible: root.step === 3
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Sign in") }
                Body { text: qsTr("Your password is only sent to %1.").arg(root.flow.host) }
                FieldLabel { text: qsTr("Username") }
                TextField {
                    id: userField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    text: root.flow.username
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                    EnterKey.type: Qt.EnterKeyNext
                    enabled: !root.flow.busy
                    Accessible.name: qsTr("Username")
                    onAccepted: passField.forceActiveFocus()
                }
                FieldLabel { text: qsTr("Password") }
                TextField {
                    id: passField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    echoMode: showPw.checked ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                    EnterKey.type: Qt.EnterKeyGo
                    enabled: !root.flow.busy
                    Accessible.name: qsTr("Password")
                    onAccepted: signInBtn.clicked()
                }
                CheckBox {
                    id: showPw
                    Layout.minimumHeight: Theme.touchMin
                    text: qsTr("Show password")
                    Accessible.name: qsTr("Show password")
                }
                Notice { bad: true; message: root.flow.signInError }
                Action {
                    id: signInBtn
                    text: root.flow.busy ? qsTr("Signing in…") : qsTr("Sign in")
                    enabled: !root.flow.busy
                    Accessible.name: root.flow.busy ? qsTr("Signing in") : qsTr("Sign in")
                    onClicked: {
                        if (!userField.text.trim().length) { root.flow.signInError = qsTr("Enter your username."); userField.forceActiveFocus(); return }
                        if (!passField.text.length) { root.flow.signInError = qsTr("Enter your password."); passField.forceActiveFocus(); return }
                        root.flow.signIn(userField.text.trim(), passField.text)
                    }
                }
                Body { font.pointSize: Theme.smallPt; text: qsTr("Oriel remembers the server address and your username. Your password is never stored; Oriel keeps a sign-in token in the system keychain instead.") }
            }
        }
    }
}
