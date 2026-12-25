// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Neutral page while the saved sign-in is restored, so a returning user never sees the sign-in form flash up. Shared by the
// desktop and the phone. After `escapeDelay` ms it offers "Sign in" and, when a cached catalog exists, "Continue offline".
Rectangle {
    id: root
    property bool canContinueOffline: false
    property int escapeDelay: 5000
    property bool touch: false
    property bool waited: false
    readonly property bool escapeShown: visible && waited
    signal continueOffline()
    signal signIn()

    color: Theme.window
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Opening Oriel")

    onVisibleChanged: { waited = false; if (visible) delay.restart(); else delay.stop() }
    Component.onCompleted: if (visible) delay.restart()
    Timer { id: delay; interval: root.escapeDelay; onTriggered: root.waited = true }

    ColumnLayout {
        anchors.centerIn: parent
        spacing: 12
        BusyIndicator { Layout.alignment: Qt.AlignHCenter; running: root.visible; implicitWidth: 28; implicitHeight: 28 }
        Label { Layout.alignment: Qt.AlignHCenter; text: qsTr("Opening Oriel…"); color: Theme.secondaryText }
        ColumnLayout {
            objectName: "splashEscape"
            visible: root.escapeShown
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 12
            spacing: 8
            Label {
                Layout.alignment: Qt.AlignHCenter
                text: qsTr("Taking longer than usual")
                color: Theme.secondaryText
            }
            Button {
                objectName: "splashContinueOffline"
                Layout.alignment: Qt.AlignHCenter
                Layout.minimumHeight: root.touch ? 48 : 0
                visible: root.canContinueOffline
                text: qsTr("Continue offline")
                onClicked: root.continueOffline()
            }
            Button {
                objectName: "splashSignIn"
                Layout.alignment: Qt.AlignHCenter
                Layout.minimumHeight: root.touch ? 48 : 0
                flat: root.canContinueOffline
                text: qsTr("Sign in")
                onClicked: root.signIn()
            }
        }
    }
}
