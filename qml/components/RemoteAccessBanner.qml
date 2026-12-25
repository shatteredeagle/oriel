// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One line when Cloudflare Access refused the app's requests (token missing, wrong or revoked): "Remote access token rejected
// or missing" plus a button to the settings section. The user stays signed in to Audiobookshelf; sync waits (treated as
// offline). Shown on the sign-in pages and over the main content, desktop and phone.
Rectangle {
    id: root
    property QtObject session
    property bool touch: false
    property string actionText: qsTr("Open Settings")
    signal openRequested()
    property bool suppress: false         // the page already shows the same sentence as its error
    readonly property var gw: {
        try { return JSON.parse(session && session.gatewayJson ? session.gatewayJson : "{}") } catch (e) { return {} }
    }
    readonly property bool storeWait: gw.phase === "storeWait"   // the key store cannot be read yet: calm, nothing is lost
    readonly property string message: storeWait ? qsTr("Waiting for the password store. Your pairing is kept; Oriel tries again by itself.") : gw.paired
        ? (gw.phase === "revoked" ? qsTr("The gateway says this device has no access. You are still signed in and nothing is lost.") : qsTr("The Oriel gateway refused the app"))
        : (["starting", "waiting", "denied", "expired", "error"].indexOf(gw.phase) >= 0
           ? qsTr("This device is not connected to the Oriel gateway")   // no pairing yet (or forgotten): not a token problem
           : qsTr("Remote access token rejected or missing"))
    visible: session ? ((session.remoteAccessBlocked || storeWait || (!!gw.paired && gw.phase === "revoked")) && !suppress) : false
    Layout.fillWidth: true
    implicitHeight: row.implicitHeight + (touch ? 16 : 12)
    color: Qt.alpha(storeWait ? Theme.highlight : Theme.error, 0.10)
    border.width: 1
    border.color: Qt.alpha(storeWait ? Theme.highlight : Theme.error, 0.55)
    radius: touch ? 8 : 5
    Accessible.role: Accessible.AlertMessage
    Accessible.name: message
    Connections {
        target: Qt.application
        function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive && root.gw.canRetry && root.session) root.session.gatewayRetry() }
    }

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 10; anchors.rightMargin: 6; anchors.topMargin: 4; anchors.bottomMargin: 4
        spacing: 8
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.message
            color: root.storeWait ? Theme.text : Theme.error
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Button {
            visible: root.storeWait || (!!root.gw.paired && root.gw.phase === "revoked")   // first ask again: the verdict may have been temporary
            text: qsTr("Try again")
            Layout.preferredHeight: root.touch ? 48 : -1
            Accessible.name: qsTr("Try again: ask the gateway whether this device has access")
            onClicked: root.session.gatewayRetry()
        }
        Button {
            text: root.actionText // plain-ok: app-owned action label
            Layout.preferredHeight: root.touch ? 48 : -1
            Accessible.name: root.actionText
            onClicked: root.openRequested()
        }
    }
}
