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
    readonly property string message: gw.paired
        ? (gw.phase === "revoked" ? qsTr("This device's access to the gateway was revoked") : qsTr("The Oriel gateway refused the app"))
        : (["starting", "waiting", "denied", "expired", "error"].indexOf(gw.phase) >= 0
           ? qsTr("This device is not connected to the Oriel gateway")   // no pairing yet (or forgotten): not a token problem
           : qsTr("Remote access token rejected or missing"))
    visible: session ? ((session.remoteAccessBlocked || (!!gw.paired && gw.phase === "revoked")) && !suppress) : false
    Layout.fillWidth: true
    implicitHeight: row.implicitHeight + (touch ? 16 : 12)
    color: Qt.alpha(Theme.error, 0.10)
    border.width: 1
    border.color: Qt.alpha(Theme.error, 0.55)
    radius: touch ? 8 : 5
    Accessible.role: Accessible.AlertMessage
    Accessible.name: message

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: 10; anchors.rightMargin: 6; anchors.topMargin: 4; anchors.bottomMargin: 4
        spacing: 8
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.message
            color: Theme.error
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Button {
            text: root.actionText
            Layout.preferredHeight: root.touch ? 48 : -1
            Accessible.name: root.actionText
            onClicked: root.openRequested()
        }
    }
}
