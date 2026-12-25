// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Connect through the Oriel gateway" (docs/remote-access.md): ask the owner's gateway for access, show the code, the key
// fingerprint, and report waiting / approved / denied /
// expired / revoked. Talks only to `session`: gatewayJson (see GatewayManager::json), gatewayRequestAccess(url),
// gatewayCancel(), gatewayClaim(code), gatewayForget().
ColumnLayout {
    id: root
    property QtObject session
    property bool touch: false
    property string serverText: ""            // the sign-in page's server address, offered as the gateway address
    readonly property var st: {
        try { return JSON.parse(session && session.gatewayJson ? session.gatewayJson : "{}") } catch (e) { return {} }
    }
    readonly property string phase: st.phase || "none"
    readonly property bool canRequest: phase === "none" || phase === "denied" || phase === "expired" || phase === "revoked" || phase === "error"
    readonly property int fieldHeight: touch ? 56 : 34
    spacing: 8

    property bool confirmingDisconnect: false
    onStChanged: if (!st.paired) confirmingDisconnect = false
    function mmss(s) { var m = Math.floor(s / 60), r = s % 60; return m + ":" + (r < 10 ? "0" : "") + r }
    function spaced(code) { return (code || "").split("").join(" ") }
    readonly property string statusText: {
        switch (phase) {
        case "starting": return qsTr("Contacting the gateway…")
        case "waiting": return st.paired ? qsTr("Waiting for the gateway to approve this device again…") : qsTr("Waiting for the owner to approve this device.")
        case "approved": return qsTr("Connected through the gateway")
        case "connecting": return qsTr("Connecting through the gateway…")
        case "offline": return qsTr("The gateway cannot be reached right now. Trying again.")
        case "denied": return qsTr("The owner denied this request.")
        case "expired": return qsTr("The code expired before it was approved. Request access again.")
        case "revoked": return st.paired ? qsTr("The gateway says this device has no access. You are still signed in and nothing is lost. Try again first; if it still says so, request access again.")
                                         : qsTr("This device's access was revoked. Request access again.")
        case "storeWait": return qsTr("Waiting for the password store. Your pairing is kept and nothing is lost; Oriel tries again by itself.")
        default: return st.message || ""
        }
    }

    Label {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        text: qsTr("The owner of the server approves this device once. No gateway password is stored on it: only a key that never leaves the device. Use the address of your Oriel gateway.")
    }

    // Foreground: a store that was locked a moment ago may be open now, a gateway that was down may be back.
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && root.st.canRetry && root.session) root.session.gatewayRetry() }
    }
    PrimaryButton {
        objectName: "gatewayTryAgain"
        visible: !!root.st.canRetry
        Layout.fillWidth: root.touch
        Layout.preferredHeight: root.touch ? 48 : -1
        highlighted: true
        text: qsTr("Try again")
        Accessible.name: qsTr("Try again: check with the gateway or the password store now")
        onClicked: root.session.gatewayRetry()
    }

    // ------------------------------------------------------------ ask for access
    Label {
        visible: root.canRequest && !!root.st.paired
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: qsTr("Requesting access again replaces this device's key with a new one and needs the owner's approval again.")
    }
    TextField {
        id: urlField
        visible: root.canRequest
        Layout.fillWidth: true; Layout.minimumHeight: root.fieldHeight
        placeholderText: qsTr("Gateway address, for example https://oriel.example.com")
        text: root.st.url || root.serverText
        inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        selectByMouse: true
        Accessible.name: qsTr("Gateway address")
        EnterKey.type: Qt.EnterKeyGo
        onAccepted: root.session.gatewayRequestAccess(text)
    }
    PrimaryButton {
        visible: root.canRequest
        Layout.fillWidth: root.touch
        Layout.preferredHeight: root.touch ? 48 : -1
        highlighted: true
        text: root.st.paired ? qsTr("Request access again") : qsTr("Request access")
        Accessible.name: root.st.paired ? qsTr("Request access again: replaces this device's key") : qsTr("Request access from the gateway")
        onClicked: root.session.gatewayRequestAccess(urlField.text)
    }

    // ------------------------------------------------------------ status (text first, colour second)
    Rectangle {
        Layout.fillWidth: true
        visible: root.statusText.length > 0 && root.phase !== "none"
        implicitHeight: statusLabel.implicitHeight + 16
        radius: root.touch ? 8 : 5
        readonly property bool bad: ["denied", "expired", "revoked", "error", "offline", "storeWait"].indexOf(root.phase) >= 0
        color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.10)
        border.width: 1
        border.color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.55)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: root.statusText
        Label { textFormat: Text.PlainText; id: statusLabel; anchors.fill: parent; anchors.margins: 8; text: root.statusText; color: parent.bad ? Theme.error : Theme.text; wrapMode: Text.Wrap; Accessible.ignored: true }
    }
    Label {
        textFormat: Text.PlainText
        Layout.fillWidth: true
        visible: root.phase !== "none" && root.phase !== "waiting" && (root.st.message || "").length > 0 && root.statusText !== root.st.message
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        text: root.st.message || ""
    }

    // ------------------------------------------------------------ waiting: code, fingerprint
    ColumnLayout {
        visible: root.phase === "waiting" && !!root.st.userCode
        Layout.fillWidth: true
        spacing: 8
        Label {
            textFormat: Text.PlainText
            visible: !!root.st.resumed
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
            text: qsTr("Your earlier request is still open: same code as before.")
        }
        Label { textFormat: Text.PlainText; text: qsTr("Give the owner this code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
        Label {
            textFormat: Text.PlainText
            id: codeLabel
            text: root.st.userCode || ""
            font.pointSize: Theme.basePt * 2
            font.weight: Font.Bold
            font.family: "monospace"
            color: Theme.text
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Pairing code") + ": " + root.spaced((root.st.userCode || "").replace("-", " dash "))
        }
        Label { textFormat: Text.PlainText; text: qsTr("Key fingerprint (the owner compares it)"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.st.fingerprint || ""
            font.family: "monospace"
            wrapMode: Text.WrapAnywhere
            color: Theme.text
            Accessible.name: qsTr("Key fingerprint") + ": " + (root.st.fingerprint || "").replace(/-/g, " ")
        }
        Label {
            textFormat: Text.PlainText
            text: qsTr("Expires in %1").arg(root.mmss(root.st.secondsLeft || 0))
            color: Theme.secondaryText
            Accessible.name: qsTr("Code expires in %1 minutes and seconds").arg(root.mmss(root.st.secondsLeft || 0))
        }
        // R2-27: there is no pairing link here. Nothing registers the oriel-gateway:// scheme and an approver's Devices list already
        // shows this request (name, key, id) within 10 seconds, so a link to copy and paste was a dead end.
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            text: qsTr("On an approved device, open Settings, Devices. This request is listed there; approve it with the code above.")
        }
        Button {
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            text: qsTr("Cancel request")
            Accessible.name: qsTr("Cancel this access request")
            onClicked: root.session.gatewayCancel()
        }

        // First device: the one-time claim code the owner prints with `npm run claim`
        Label { textFormat: Text.PlainText; text: qsTr("First device? Claim with the owner's code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Layout.topMargin: 6 }
        TextField {
            id: claimField
            Layout.fillWidth: true; Layout.minimumHeight: root.fieldHeight
            placeholderText: qsTr("Claim code, for example ABCDE-FGHJK")
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
            enabled: !root.st.claiming
            Accessible.name: qsTr("One-time claim code")
            onAccepted: root.session.gatewayClaim(text)
        }
        Button {
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            enabled: claimField.text.trim().length > 0 && !root.st.claiming
            text: root.st.claiming ? qsTr("Claiming…") : qsTr("Claim with code")
            Accessible.name: qsTr("Claim this device with the one-time code")
            onClicked: root.session.gatewayClaim(claimField.text)
        }
    }

    // ------------------------------------------------------------ connected
    ColumnLayout {
        visible: !!root.st.paired
        Layout.fillWidth: true
        spacing: 6
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text; text: qsTr("Gateway: %1").arg(root.st.url || "") }
        Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.family: "monospace"; text: qsTr("This device's key: %1").arg(root.st.fingerprint || "") }
        Label { textFormat: Text.PlainText; visible: !!root.st.keyKind; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                text: root.st.keyKind === "android-keystore" ? qsTr("The key is held by the Android Keystore and cannot be exported.") : qsTr("The key is kept in the system password store.") }
        // Two steps, like Revoke: forgetting the key means the owner has to approve this device again.
        Label {
            textFormat: Text.PlainText; objectName: "disconnectWarning"
            visible: root.confirmingDisconnect
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.text
            text: qsTr("This deletes this device's key. The owner has to approve this device again before it can connect.")
        }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Button {
                objectName: "disconnectButton"
                height: root.touch ? 48 : implicitHeight
                width: root.touch && !root.confirmingDisconnect ? parent.width : implicitWidth
                text: root.confirmingDisconnect ? qsTr("Confirm disconnect") : qsTr("Disconnect this device")
                Accessible.name: root.confirmingDisconnect ? qsTr("Confirm: disconnect this device from the gateway and delete its key") : qsTr("Disconnect this device from the gateway and delete its key")
                onClicked: { if (root.confirmingDisconnect) { root.confirmingDisconnect = false; root.session.gatewayForget() } else root.confirmingDisconnect = true }
            }
            Button {
                objectName: "disconnectCancel"
                visible: root.confirmingDisconnect
                height: root.touch ? 48 : implicitHeight
                text: qsTr("Cancel")
                onClicked: root.confirmingDisconnect = false
            }
        }
    }
}
