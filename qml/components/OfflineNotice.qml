// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// One line that says the library on screen is the saved copy because the server could not be reached (R3U-14): signed in, the
// last refresh of the library failed, and books are still shown. Downloaded books still play; the rest need the server.
// Try again refreshes the library.
Rectangle {
    id: root
    objectName: "offlineNotice"
    property QtObject session
    property QtObject library
    property bool touch: false
    readonly property bool offline: !!session && session.loggedIn === true && !!library
        && library.error !== undefined && String(library.error).length > 0 && library.count > 0
    readonly property string text: qsTr("Offline: showing your library as last saved. Downloaded books still play; the rest need the server.")

    visible: offline
    implicitHeight: row.implicitHeight + 12
    radius: 8
    color: Theme.base
    border.width: 1
    border.color: Theme.separator
    Accessible.role: Accessible.StaticText
    Accessible.name: text

    RowLayout {
        id: row
        anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; leftMargin: 12; rightMargin: 4 }
        spacing: 8
        Label {
            objectName: "offlineNoticeText"
            Layout.fillWidth: true
            text: root.text
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            color: Theme.secondaryText
            Accessible.ignored: true
        }
        Button {
            objectName: "offlineRetry"
            visible: !!root.library && typeof root.library.refresh === "function"
            Layout.minimumHeight: root.touch ? 48 : 0
            text: qsTr("Try again")
            flat: true
            enabled: !(root.library && root.library.loading === true)
            onClicked: root.library.refresh()
        }
    }
}
