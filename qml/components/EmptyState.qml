// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Centered "nothing here" message with an optional action.
Item {
    id: root
    property string heading
    property string body
    property string actionText
    signal action()

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 360)
        spacing: 6
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.heading
            font.pointSize: Theme.titlePt * 0.9
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.body
            color: Theme.secondaryText
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: 8
            visible: root.actionText.length > 0
            Layout.minimumHeight: Theme.isMobile ? Theme.touchMin : 0
            text: root.actionText // plain-ok: app-owned action label
            onClicked: root.action()
        }
    }
}
