// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Devices": shown only on a device the owner allowed to approve others (canApprove: claimed with the one-time code, or approved with
// that right). Such a device is device-signed on the gateway: it lists the open requests (Approve with the code read off the other
// screen, or Deny) and the approved/revoked devices (Revoke; never itself). The owner can do more on the gateway's admin page.
ColumnLayout {
    id: root
    property QtObject session
    property bool touch: false
    readonly property var st: {
        try { return JSON.parse(session && session.gatewayJson ? session.gatewayJson : "{}") } catch (e) { return {} }
    }
    readonly property var pendingRows: st.pending || []
    readonly property var deviceRows: st.devices || []
    visible: !!st.paired && !!st.canApprove
    // The device whose revoke is waiting for its second tap. Kept here, not in the rows: the rows are rebuilt on every refresh (every 10 s).
    property string confirmingId: ""
    spacing: 8
    function when(unix) { return unix ? Qt.formatDateTime(new Date(unix * 1000), "yyyy-MM-dd HH:mm") : "" }
    onVisibleChanged: if (visible && session) Qt.callLater(function () { if (root.session) root.session.gatewayRefreshDevices() })
    Timer {
        interval: 10000; repeat: true; running: root.visible && !!root.session
        onTriggered: root.session.gatewayRefreshDevices()
    }

    Label { textFormat: Text.PlainText; text: qsTr("This device"); font.weight: Font.DemiBold; color: Theme.text }
    Label {
        textFormat: Text.PlainText
        Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.family: "monospace"
        text: qsTr("Key %1, allowed to approve other devices").arg(root.st.fingerprint || "")
    }
    Label {
        textFormat: Text.PlainText
        visible: (root.st.devicesMessage || "").length > 0
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: root.st.devicesMessage || ""
        Accessible.role: Accessible.StaticText
    }
    Label { textFormat: Text.PlainText; text: qsTr("Waiting for approval"); font.weight: Font.DemiBold; color: Theme.text; Layout.topMargin: 6 }
    Label {
        textFormat: Text.PlainText
        visible: root.pendingRows.length === 0
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: root.st.devicesLoaded ? qsTr("No device is asking for access right now.") : qsTr("Loading…")
    }
    Repeater {
        model: root.pendingRows
        delegate: ColumnLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 4
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text
                text: modelData.name + " (" + modelData.platform + ")"
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.family: "monospace"; font.pointSize: Theme.smallPt
                text: qsTr("Key %1, id %2").arg(modelData.fingerprint).arg(modelData.deviceId)
            }
            RowLayout {
                Button {
                    Layout.preferredHeight: root.touch ? 48 : -1
                    text: qsTr("Approve")
                    Accessible.name: qsTr("Approve %1: enter the code it shows").arg(modelData.name)
                    onClicked: { linkField.text = modelData.deviceId; codeField.text = ""; codeField.forceActiveFocus() }
                }
                Button {
                    Layout.preferredHeight: root.touch ? 48 : -1
                    text: qsTr("Deny")
                    Accessible.name: qsTr("Deny %1").arg(modelData.name)
                    onClicked: root.session.gatewayDeny(modelData.deviceId)
                }
            }
        }
    }
    Label { textFormat: Text.PlainText; text: qsTr("Approve a new device"); font.weight: Font.DemiBold; color: Theme.text; Layout.topMargin: 6 }
    Label {
        textFormat: Text.PlainText
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: qsTr("On the new device, open Remote access and Request access. It appears under Waiting for approval above within a few seconds: tap Approve there, then type the code it shows.")
    }
    TextField {
        id: linkField
        Layout.fillWidth: true; Layout.minimumHeight: root.touch ? 56 : 34
        placeholderText: qsTr("Device id")
        inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
        Accessible.name: qsTr("Device id of the new device")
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
        Label { textFormat: Text.PlainText; id: msg; anchors.fill: parent; anchors.margins: 8; wrapMode: Text.Wrap; text: root.st.approveMessage || ""; color: Theme.text; Accessible.ignored: true }
    }
    RowLayout {
        Layout.fillWidth: true
        PrimaryButton {
            id: approve
            Layout.fillWidth: root.touch
            Layout.preferredHeight: root.touch ? 48 : -1
            highlighted: true
            enabled: !root.st.approveBusy && linkField.text.trim().length > 0 && codeField.text.trim().length > 0
            text: root.st.approveBusy ? qsTr("Approving…") : qsTr("Approve")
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
    Label { textFormat: Text.PlainText; text: qsTr("Devices"); font.weight: Font.DemiBold; color: Theme.text; Layout.topMargin: 6 }
    Label {
        textFormat: Text.PlainText
        visible: root.deviceRows.length === 0
        Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
        text: root.st.devicesLoaded ? qsTr("No devices yet.") : qsTr("Loading…")
    }
    Repeater {
        model: root.deviceRows
        delegate: ColumnLayout {
            id: row
            required property var modelData
            readonly property bool confirming: root.confirmingId !== "" && root.confirmingId === modelData.deviceId
            readonly property bool revoked: modelData.status === "revoked"
            Layout.fillWidth: true
            spacing: 4
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.text
                text: modelData.name + (modelData.self ? qsTr(" (this device)") : "") + (row.revoked ? qsTr(" - revoked") : "")
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true; wrapMode: Text.WrapAnywhere; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                text: modelData.platform + (modelData.canApprove ? qsTr(", may approve others") : "") +
                      (modelData.lastSeen ? qsTr(", last seen %1").arg(root.when(modelData.lastSeen)) : "")
            }
            RowLayout {
                visible: !row.revoked
                Button {
                    Layout.preferredHeight: root.touch ? 48 : -1
                    enabled: !modelData.self
                    text: row.confirming ? qsTr("Confirm revoke") : qsTr("Revoke")
                    Accessible.name: modelData.self ? qsTr("Revoke is not available for this device") : qsTr("Revoke %1").arg(modelData.name)
                    onClicked: { if (row.confirming) { root.confirmingId = ""; root.session.gatewayRevoke(modelData.deviceId) } else root.confirmingId = modelData.deviceId }
                }
                Button {
                    visible: row.confirming
                    Layout.preferredHeight: root.touch ? 48 : -1
                    text: qsTr("Keep")
                    Accessible.name: qsTr("Keep %1").arg(modelData.name)
                    onClicked: root.confirmingId = ""
                }
            }
            Label {
                textFormat: Text.PlainText
                visible: !!modelData.self
                Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                text: qsTr("A device cannot revoke itself. Use Disconnect this device, or ask the owner.")
            }
        }
    }
}
