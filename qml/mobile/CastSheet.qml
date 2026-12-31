// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Cast device picker for Now Playing (docs/cast-design.md 5.6). "This device" first, then the devices found on the network, then
// "Add by IP address" for networks where discovery does not reach. Picking a device moves playback there at the same position;
// picking "This device" brings it back. Content of a bottom sheet, like SpeedSheet: the host sizes it by implicitHeight.
// `cast` is the core's cast object (CastController in the core, RemoteCast in the UI process).
Item {
    id: root
    property QtObject player
    property QtObject prefs          // unused; the sheets of Now Playing are all opened with the same props
    property QtObject cast
    property var win: null
    signal closeRequested()

    readonly property bool connected: cast !== null && cast.state === "connected"
    readonly property bool busy: cast !== null && (cast.state === "connecting" || cast.state === "reconnecting")
    property bool addOpen: false

    function pick(id) { if (cast) cast.connectDevice(id) }
    function back() { if (cast) cast.stopCasting(); closeRequested() }
    function addByIp() {
        var h = hostField.text.trim()
        if (h.length === 0 || !cast) return
        cast.connectHost(h)
        hostField.text = ""
        addOpen = false
    }

    Component.onCompleted: if (cast) { cast.clearError(); cast.startDiscovery() }
    Component.onDestruction: if (cast) cast.stopDiscovery()
    // connected: the sheet has done its job
    onConnectedChanged: if (connected) closeRequested()

    implicitHeight: col.implicitHeight + 24
    implicitWidth: 360
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Cast to a device")

    ColumnLayout {
        id: col
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: 4 }
        spacing: 0
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.bottomMargin: 4
            text: qsTr("Cast to a device")
            font.weight: Font.DemiBold
            font.pointSize: Theme.basePt * 1.15
            Accessible.role: Accessible.Heading
        }
        Label {
            objectName: "castError"
            visible: root.cast !== null && root.cast.error.length > 0
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.bottomMargin: 8
            text: root.cast ? root.cast.error : ""
            color: Theme.error
            wrapMode: Text.Wrap
        }
        SheetRow {
            objectName: "castThisDevice"
            Layout.fillWidth: true
            glyph: "phone"
            text: qsTr("This device")
            selected: !root.connected && !root.busy
            onClicked: root.back()
        }
        Repeater {
            model: root.cast ? root.cast.devices : null
            delegate: SheetRow {
                id: dev
                required property int index
                // the row's fields through the model's get(): a role called id cannot be a delegate property
                readonly property var row: { var d = root.cast ? root.cast.devices : null; return d && d.count > dev.index && dev.index >= 0 ? d.get(dev.index) : null }
                readonly property string devName: row && row.name ? row.name : ""
                readonly property string devId: row && row.id ? row.id : ""
                objectName: "castDevice"
                Layout.fillWidth: true
                glyph: "cast"
                text: devName
                selected: root.cast !== null && devId.length > 0 && root.cast.deviceId === devId && (root.connected || root.busy)
                Accessible.name: selected ? qsTr("%1, %2").arg(devName).arg(root.connected ? qsTr("connected") : qsTr("connecting")) : devName
                onClicked: root.pick(devId)
            }
        }
        Label {
            objectName: "castSearching"
            visible: root.cast !== null && root.cast.discoveryAvailable && root.cast.discovering && root.cast.devices.count === 0
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.topMargin: 8; Layout.bottomMargin: 8
            text: qsTr("Looking for devices on this network...")
            color: Theme.secondaryText
            wrapMode: Text.Wrap
        }
        Label {
            objectName: "castNoDiscovery"
            visible: root.cast !== null && !root.cast.discoveryAvailable
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.topMargin: 8; Layout.bottomMargin: 8
            text: qsTr("This device cannot look for cast devices right now. You can still add one by its IP address.")
            color: Theme.secondaryText
            wrapMode: Text.Wrap
        }
        SheetRow {
            objectName: "castAddByIp"
            Layout.fillWidth: true
            glyph: "plus"
            text: qsTr("Add by IP address")
            onClicked: { root.addOpen = !root.addOpen; if (root.addOpen) hostField.forceActiveFocus() }
        }
        RowLayout {
            visible: root.addOpen
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            spacing: 8
            TextField {
                id: hostField
                objectName: "castHost"
                Layout.fillWidth: true
                Layout.preferredHeight: 48
                placeholderText: qsTr("For example 192.168.1.20")
                inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhPreferNumbers | Qt.ImhNoAutoUppercase
                Accessible.name: qsTr("IP address of the cast device")
                onAccepted: root.addByIp()
            }
            Button {
                objectName: "castAddGo"
                text: qsTr("Connect")
                Layout.preferredHeight: 48
                hoverEnabled: false
                enabled: hostField.text.trim().length > 0
                onClicked: root.addByIp()
            }
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
            Layout.topMargin: 8
            text: qsTr("The device plays the book from your server, so the server must be reachable from it: the same network, with a plain http address or a publicly trusted https certificate. Speed is limited to 2x while casting.")
            wrapMode: Text.Wrap
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
        }
    }
}
