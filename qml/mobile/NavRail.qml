// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Layouts
import "../components"

// Tablet navigation rail (600 dp and wider): the same four destinations as TabBar, on the leading edge.
Rectangle {
    id: root
    property var tabs: []
    property int currentIndex: 0
    signal tabClicked(int index)
    color: Theme.surface
    implicitWidth: Theme.railWidth + Theme.safeLeft
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Main navigation")

    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.separator }
    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: Theme.safeTop + 8
        anchors.leftMargin: Theme.safeLeft
        spacing: 4
        Repeater {
            model: root.tabs
            NavItem {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.preferredHeight: 64
                railStyle: true
                text: modelData.text
                glyph: modelData.glyph
                badge: modelData.badge || ""
                current: index === root.currentIndex
                onClicked: root.tabClicked(index)
            }
        }
        Item { Layout.fillHeight: true }
    }
}
