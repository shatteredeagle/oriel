// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Devices": shown only on a device the owner allowed to approve others (claimed with the one-time code). The gateway lets such a
// device approve a request (device-signed, with the code read off the other screen); the list of devices, Deny and Revoke are
// owner actions on the gateway's admin page, so they are not offered here.
ColumnLayout {
    id: root
    property QtObject session
    property bool touch: false
    readonly property var st: {
        try { return JSON.parse(session && session.gatewayJson ? session.gatewayJson : "{}") } catch (e) { return {} }
    }
    visible: !!st.paired && !!st.canApprove
    spacing: 8

    Label { text: qsTr("This device"); font.weight: Font.DemiBold; color: Theme.text }
    Label {
        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.family: "monospace"
        text: qsTr("Key %1, allowed to approve other devices").arg(root.st.fingerprint || "")
    }
    Label { text: qsTr("Approve a new device"); font.weight: Font.DemiBold; color: Theme.text; Layout.topMargin: 6 }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: qsTr("On the new device, open Remote access and Request access. Paste its pairing link here, then type the code it shows.")
    }
    TextField {
        id: linkField
        Layout.fillWidth: true; Layout.minimumHeight: root.touch ? 56 : 34
        placeholderText: qsTr("Pairing link or device id")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        Accessible.name: qsTr("Pairing link or device id of the new device")
    }
    TextField {
        id: codeField
        Layout.fillWidth: true; Layout.minimumHeight: root.touch ? 56 : 34
        placeholderText: qsTr("Code shown on the new device")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        Accessible.name: qsTr("Code shown on the new device")
        onAccepted: approve.clicked()
    }
    Rectangle {
        Layout.fillWidth: true
        visible: (root.st.approveMessage || "").length > 0
        implicitHeight: msg.implicitHeight + 16
        radius: 5
        color: Qt.alpha(root.st.approveOk ? Theme.highlight : Theme.error, 0.10)
        border.width: 1
        border.color: Qt.alpha(root.st.approveOk ? Theme.highlight : Theme.error, 0.55)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: root.st.approveMessage || ""
        Label { id: msg; anchors.fill: parent; anchors.margins: 8; wrapMode: Text.Wrap; text: root.st.approveMessage || ""; color: Theme.text; Accessible.ignored: true }
    }
    RowLayout {
        Layout.fillWidth: true
        Button {
            id: approve
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            highlighted: true
            enabled: !root.st.approveBusy && linkField.text.trim().length > 0 && codeField.text.trim().length > 0
            text: root.st.approveBusy ? qsTr("Approving...") : qsTr("Approve")
            Accessible.name: qsTr("Approve the new device")
            onClicked: root.session.gatewayApprove(linkField.text, codeField.text)
        }
        Button {
            Layout.preferredHeight: root.touch ? 48 : -1
            text: qsTr("Clear")
            Accessible.name: qsTr("Clear the approval fields")
            onClicked: { linkField.text = ""; codeField.text = "" }
        }
    }
    Label {
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: qsTr("Deny, Revoke and the list of devices are on the gateway's admin page.")
    }
}
