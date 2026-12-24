// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// The sign-in forms' note under the server address when it starts with http://: allowed (many servers are LAN-only), but
// say what it means. Text and a box, not colour alone. Shared by views/LoginView.qml and mobile/LoginPage.qml.
Rectangle {
    id: root
    property string address
    property bool touch: false
    readonly property bool plainHttp: /^http:\/\//i.test(address.trim())
    Layout.fillWidth: true
    visible: plainHttp
    implicitHeight: httpText.implicitHeight + 16
    radius: touch ? 8 : 5
    color: Qt.alpha(Theme.error, 0.10)
    border.width: 1
    border.color: Qt.alpha(Theme.error, 0.55)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: httpText.text
    Label {
        textFormat: Text.PlainText
        id: httpText
        anchors.fill: parent; anchors.margins: 8
        text: qsTr("This address is not encrypted (http://). Anyone on the network can read your password. That is usually fine for a server that is only reachable at home.")
        wrapMode: Text.Wrap
        color: Theme.text
        font.pointSize: Theme.smallPt
    }
}
