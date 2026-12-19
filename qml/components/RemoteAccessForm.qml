// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// "Remote access (Cloudflare Access)": the service token that lets the app through a Cloudflare Access gateway in front of the
// server (docs/remote-access.md). Used by the desktop and phone sign-in pages (collapsed) and both Settings pages (open).
// Talks only to `session`: remoteAccessConfigured, remoteAccessHint (last 4 of the id), remoteAccessBlocked,
// remoteAccessError, setRemoteAccess(idOrToken, secret), clearRemoteAccess(). The secret is never shown again once saved.
ColumnLayout {
    id: root
    property QtObject session
    property bool touch: false           // phone: 56 dp fields and a one-tap paste
    property bool collapsible: false     // sign-in page: starts closed behind a heading row
    property bool expanded: !collapsible
    property bool paste: touch           // offer "Paste token" (Android and the phone shell)
    readonly property bool configured: session ? session.remoteAccessConfigured : false
    readonly property string hint: session ? session.remoteAccessHint : ""
    readonly property string failure: session ? session.remoteAccessError : ""
    readonly property bool filled: idField.text.trim().length > 0
    readonly property int fieldHeight: touch ? 56 : implicitFieldHeight
    readonly property int implicitFieldHeight: 34
    spacing: 8

    // Saves what is typed (called by the sign-in page before it signs in, so one tap on "Sign In" is enough).
    // True when there was nothing to save, or it was accepted.
    function commitIfFilled() {
        if (!filled) return true
        save()
        return !(session && session.remoteAccessError.length > 0)
    }
    function save() {
        if (!session || !filled) return
        awaiting = true            // the answer may come later (phone shell: the core is another process)
        session.setRemoteAccess(idField.text.trim(), secretField.text.trim())
    }
    property bool awaiting: false
    Connections {
        target: root.session
        function onAccessChanged() {
            if (!root.awaiting) return
            root.awaiting = false
            if (root.session.remoteAccessError.length === 0) { idField.text = ""; secretField.text = "" }
        }
    }
    function open() { expanded = true }
    // when the gateway refuses us the sign-in page opens the section by itself: that is where the fix is
    readonly property bool refused: session ? session.remoteAccessBlocked : false
    onRefusedChanged: if (refused) expanded = true
    Component.onCompleted: if (refused) expanded = true

    // ---------------------------------------------------------------- heading row (sign-in page)
    AbstractButton {
        id: head
        visible: root.collapsible
        Layout.fillWidth: true
        Layout.preferredHeight: root.touch ? 48 : 32
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Remote access (Cloudflare Access)") + (root.configured ? ", " + qsTr("configured") : "")
        Accessible.description: root.expanded ? qsTr("Expanded") : qsTr("Collapsed")
        onClicked: root.expanded = !root.expanded
        background: Rectangle { color: head.down ? Theme.hover : "transparent"; radius: 6; border.width: head.visualFocus ? 2 : 0; border.color: Theme.highlight }
        contentItem: RowLayout {
            spacing: 6
            Glyph { Layout.preferredWidth: 18; Layout.preferredHeight: 18; name: "chevron-right"; color: Theme.secondaryText; rotation: root.expanded ? 90 : 0 }
            Label {
                Layout.fillWidth: true
                text: qsTr("Remote access (Cloudflare Access)")
                color: Theme.text
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Accessible.ignored: true
            }
            Label {
                visible: root.configured
                text: qsTr("On")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                Accessible.ignored: true
            }
        }
    }

    // ---------------------------------------------------------------- body
    ColumnLayout {
        visible: root.expanded
        Layout.fillWidth: true
        spacing: 8

        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: Theme.secondaryText
            font.pointSize: Theme.smallPt
            text: qsTr("Only for a server behind Cloudflare Access with a service token. Oriel sends this token with every request, so the same address works at home and away. Leave it empty for a normal server.")
        }

        // status: text first, colour second
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.text
                text: root.configured ? qsTr("Configured, Client ID ending %1").arg(root.hint) : qsTr("Not set")
                Accessible.name: qsTr("Remote access status") + ": " + text
            }
        }

        TextField {
            id: idField
            Layout.fillWidth: true; Layout.minimumHeight: root.fieldHeight
            placeholderText: root.configured ? qsTr("New Client ID, or paste id:secret") : qsTr("Client ID, or paste id:secret")
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLatin
            selectByMouse: true
            enabled: !root.session || !root.session.busy
            Accessible.name: qsTr("Cloudflare Access Client ID")
            EnterKey.type: Qt.EnterKeyNext
            onAccepted: secretField.forceActiveFocus()
        }
        TextField {
            id: secretField
            Layout.fillWidth: true; Layout.minimumHeight: root.fieldHeight
            echoMode: TextInput.Password
            placeholderText: qsTr("Client Secret (not needed for id:secret or oriel-access://)")
            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLatin
            selectByMouse: true
            enabled: !root.session || !root.session.busy
            Accessible.name: qsTr("Cloudflare Access Client Secret")
            EnterKey.type: Qt.EnterKeyDone
            onAccepted: root.save()
        }

        Rectangle {
            Layout.fillWidth: true
            visible: root.failure.length > 0
            implicitHeight: failText.implicitHeight + 16
            radius: root.touch ? 8 : 5
            color: Qt.alpha(Theme.error, 0.10)
            border.width: 1
            border.color: Qt.alpha(Theme.error, 0.55)
            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.failure
            Label { id: failText; anchors.fill: parent; anchors.margins: 8; text: root.failure; color: Theme.error; wrapMode: Text.Wrap }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Button {
                visible: root.paste
                Layout.fillWidth: root.touch
                text: qsTr("Paste token")
                Layout.preferredHeight: root.touch ? 48 : -1
                Accessible.name: qsTr("Paste the access token from the clipboard and save it")
                onClicked: { idField.text = ""; secretField.text = ""; idField.paste(); root.save() }
            }
            Button {
                Layout.fillWidth: root.touch
                text: root.configured ? qsTr("Replace token") : qsTr("Save token")
                highlighted: true
                enabled: root.filled
                Layout.preferredHeight: root.touch ? 48 : -1
                Accessible.name: root.configured ? qsTr("Replace the access token") : qsTr("Save the access token")
                onClicked: root.save()
            }
            Button {
                visible: root.configured
                Layout.fillWidth: root.touch
                text: qsTr("Clear")
                Layout.preferredHeight: root.touch ? 48 : -1
                Accessible.name: qsTr("Remove the access token")
                onClicked: { if (root.session) root.session.clearRemoteAccess() }
            }
            Item { Layout.fillWidth: !root.touch }
        }
    }
}
