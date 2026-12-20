// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Connect through the Oriel gateway" (docs/remote-access.md): ask the owner's gateway for access, show the code, the key
// fingerprint and a QR (gateway address and device id only, never a secret), and report waiting / approved / denied /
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

    function mmss(s) { var m = Math.floor(s / 60), r = s % 60; return m + ":" + (r < 10 ? "0" : "") + r }
    function spaced(code) { return (code || "").split("").join(" ") }
    readonly property string statusText: {
        switch (phase) {
        case "starting": return qsTr("Contacting the gateway...")
        case "waiting": return st.paired ? qsTr("Waiting for the gateway to approve this device again...") : qsTr("Waiting for the owner to approve this device.")
        case "approved": return qsTr("Connected through the gateway")
        case "connecting": return qsTr("Connecting through the gateway...")
        case "offline": return qsTr("The gateway cannot be reached right now. Trying again.")
        case "denied": return qsTr("The owner denied this request.")
        case "expired": return qsTr("The code expired before it was approved. Request access again.")
        case "revoked": return qsTr("This device's access was revoked. Request access again.")
        default: return st.message || ""
        }
    }

    Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        font.pointSize: Theme.smallPt
        text: qsTr("The owner of the server approves this device once. No password or token is stored on it: only a key that never leaves the device. Use the address of your Oriel gateway.")
    }

    // ------------------------------------------------------------ ask for access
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
    Button {
        visible: root.canRequest
        Layout.fillWidth: root.touch
        Layout.preferredHeight: root.touch ? 48 : -1
        highlighted: true
        text: qsTr("Request access")
        Accessible.name: qsTr("Request access from the gateway")
        onClicked: root.session.gatewayRequestAccess(urlField.text)
    }

    // ------------------------------------------------------------ status (text first, colour second)
    Rectangle {
        Layout.fillWidth: true
        visible: root.statusText.length > 0 && root.phase !== "none"
        implicitHeight: statusLabel.implicitHeight + 16
        radius: root.touch ? 8 : 5
        readonly property bool bad: ["denied", "expired", "revoked", "error", "offline"].indexOf(root.phase) >= 0
        color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.10)
        border.width: 1
        border.color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.55)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: root.statusText
        Label { id: statusLabel; anchors.fill: parent; anchors.margins: 8; text: root.statusText; color: parent.bad ? Theme.error : Theme.text; wrapMode: Text.Wrap; Accessible.ignored: true }
    }
    Label {
        Layout.fillWidth: true
        visible: root.phase !== "none" && root.phase !== "waiting" && (root.st.message || "").length > 0 && root.statusText !== root.st.message
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        text: root.st.message || ""
    }

    // ------------------------------------------------------------ waiting: code, fingerprint, QR
    ColumnLayout {
        visible: root.phase === "waiting" && !!root.st.userCode
        Layout.fillWidth: true
        spacing: 8
        Label {
            visible: !!root.st.resumed
            Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
            text: qsTr("Your earlier request is still open: same code as before.")
        }
        Label { text: qsTr("Give the owner this code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
        Label {
            id: codeLabel
            text: root.st.userCode || ""
            font.pointSize: Theme.basePt * 2
            font.weight: Font.Bold
            font.family: "monospace"
            color: Theme.text
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Pairing code") + ": " + root.spaced((root.st.userCode || "").replace("-", " dash "))
        }
        Label { text: qsTr("Key fingerprint (the owner compares it)"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
        Label {
            Layout.fillWidth: true
            text: root.st.fingerprint || ""
            font.family: "monospace"
            wrapMode: Text.WrapAnywhere
            color: Theme.text
            Accessible.name: qsTr("Key fingerprint") + ": " + (root.st.fingerprint || "").replace(/-/g, " ")
        }
        Label {
            text: qsTr("Expires in %1").arg(root.mmss(root.st.secondsLeft || 0))
            color: Theme.secondaryText
            Accessible.name: qsTr("Code expires in %1 minutes and seconds").arg(root.mmss(root.st.secondsLeft || 0))
        }
        // QR: the gateway address and this device's id. Always black on white, with a quiet zone, so any scanner reads it.
        Rectangle {
            id: qrBox
            readonly property var rows: root.st.qr || []
            visible: rows.length > 0
            Layout.preferredWidth: root.touch ? 220 : 180
            Layout.preferredHeight: Layout.preferredWidth
            color: "white"
            border.width: 1; border.color: Theme.separator
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("QR code with the gateway address and this device's id, no secret")
            Canvas {
                anchors.fill: parent
                anchors.margins: 8
                property var rows: qrBox.rows
                onRowsChanged: requestPaint()
                onPaint: {
                    var c = getContext("2d")
                    c.reset()
                    c.fillStyle = "white"; c.fillRect(0, 0, width, height)
                    var n = rows.length
                    if (n === 0) return
                    var m = Math.floor(Math.min(width, height) / n)
                    var off = Math.floor((Math.min(width, height) - m * n) / 2)
                    c.fillStyle = "black"
                    for (var y = 0; y < n; y++) for (var x = 0; x < n; x++)
                        if (rows[y].charAt(x) === "1") c.fillRect(off + x * m, off + y * m, m, m)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            text: qsTr("The QR code and the link hold only the gateway address and this device's id. The code above is never inside them.")
        }
        TextField {
            Layout.fillWidth: true; Layout.minimumHeight: root.fieldHeight
            readOnly: true
            selectByMouse: true
            text: root.st.qrText || ""
            Accessible.name: qsTr("Pairing link for another approved device")
        }
        Button {
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            text: qsTr("Cancel request")
            Accessible.name: qsTr("Cancel this access request")
            onClicked: root.session.gatewayCancel()
        }

        // First device: the one-time claim code the owner prints with `npm run claim`
        Label { text: qsTr("First device? Claim with the owner's code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Layout.topMargin: 6 }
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
            text: root.st.claiming ? qsTr("Claiming...") : qsTr("Claim with code")
            Accessible.name: qsTr("Claim this device with the one-time code")
            onClicked: root.session.gatewayClaim(claimField.text)
        }
    }

    // ------------------------------------------------------------ connected
    ColumnLayout {
        visible: !!root.st.paired
        Layout.fillWidth: true
        spacing: 6
        Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text; text: qsTr("Gateway: %1").arg(root.st.url || "") }
        Label { Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.family: "monospace"; text: qsTr("This device's key: %1").arg(root.st.fingerprint || "") }
        Label { visible: !!root.st.keyKind; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                text: root.st.keyKind === "android-keystore" ? qsTr("The key is held by the Android Keystore and cannot be exported.") : qsTr("The key is kept in the system password store.") }
        Button {
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            text: qsTr("Disconnect this device")
            Accessible.name: qsTr("Disconnect this device from the gateway and delete its key")
            onClicked: root.session.gatewayForget()
        }
    }
}
