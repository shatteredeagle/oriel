// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// One transient message with an optional action ("Undo"). MobileWindow owns the single instance
// (showSnackbar). Plain filled bar, no shadow; the action has a 48 dp target.
Rectangle {
    id: root
    property string text: ""
    property string actionText: ""
    property var callback: null
    property int duration: 6000
    readonly property bool shown: opacity > 0
    signal dismissed()

    function show(t, a, cb) {
        text = t; actionText = a || ""; callback = cb || null
        visible = true; opacity = 1
        hideTimer.interval = actionText.length ? Math.max(duration, 8000) : duration
        hideTimer.restart()
    }
    function dismiss() { hideTimer.stop(); opacity = 0 }

    visible: false
    opacity: 0
    height: Math.max(Theme.touchMin, row.implicitHeight + 8)
    radius: 8
    color: Theme.schemeDark ? "#e4e5e8" : "#2c2d31"
    Behavior on opacity {
        NumberAnimation {
            duration: Theme.ms(150)
            onRunningChanged: if (!running && root.opacity === 0) { root.visible = false; root.dismissed() }
        }
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: actionText.length ? qsTr("%1. %2 available").arg(text).arg(actionText) : text

    Timer { id: hideTimer; onTriggered: root.dismiss() }

    RowLayout {
        id: row
        anchors.fill: parent
        anchors.leftMargin: Theme.gutter
        anchors.rightMargin: 4
        spacing: 8
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.text
            color: Theme.schemeDark ? "#1b1c1f" : "#f4f4f6"
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            Accessible.ignored: true
        }
        AbstractButton {
            visible: root.actionText.length > 0
            Layout.preferredHeight: Theme.touchMin
            Layout.preferredWidth: Math.max(Theme.touchMin, actionLabel.implicitWidth + 24)
            Accessible.name: root.actionText
            Accessible.role: Accessible.Button
            onClicked: { var cb = root.callback; root.dismiss(); if (cb) cb() }
            contentItem: Label {
                textFormat: Text.PlainText
                id: actionLabel
                text: root.actionText
                color: Theme.schemeDark ? "#1c4f86" : "#8ec1f5"
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
