// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Shown on the sign-in forms once the Oriel gateway has approved this device. When the sign-in fields are already filled the page signs in
// by itself (autoSignIn is emitted once, as the cue appears) and the cue says so; with empty fields the next step is Sign In, which is easy
// to miss because the pairing panel sits below the fields. Text and a box, not colour alone.
Rectangle {
    id: root
    property QtObject session
    property bool touch: false
    readonly property var gw: {
        try { return JSON.parse(session && session.gatewayJson ? session.gatewayJson : "{}") } catch (e) { return {} }
    }
    property bool fieldsFilled: false          // set by the page: server, username and password are all typed
    signal autoSignIn()
    readonly property string message: fieldsFilled ? qsTr("Approved. This device is connected through the gateway. Signing you in...")
                                                    : qsTr("Approved. This device is connected through the gateway. Press Sign In.")
    onVisibleChanged: if (visible && fieldsFilled && !(session && session.busy)) Qt.callLater(function () { if (root.visible && root.fieldsFilled) root.autoSignIn() })
    Layout.fillWidth: true
    visible: !!gw.paired && gw.phase === "approved" && !(session && session.loggedIn)
    implicitHeight: cueText.implicitHeight + 16
    radius: touch ? 8 : 5
    color: Qt.alpha(Theme.highlight, 0.10)
    border.width: 1
    border.color: Qt.alpha(Theme.highlight, 0.55)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: message
    Label {
        textFormat: Text.PlainText
        id: cueText
        anchors.fill: parent; anchors.margins: 8
        text: root.message
        wrapMode: Text.Wrap
        color: Theme.text
        Accessible.ignored: true
    }
}
