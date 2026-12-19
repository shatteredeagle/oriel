// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Layouts
import "../components"

// Phone bottom tab bar (named PhoneTabBar: QtQuick.Controls has a TabBar that would shadow it): Home, Library, Downloads, Settings. 64 dp plus the bottom safe-area inset.
// Tablets use NavRail with the same `model` and signals.
Rectangle {
    id: root
    property var tabs: []                     // [{ key, text, glyph, badge }]
    property int currentIndex: 0
    signal tabClicked(int index)              // also for the active tab (scroll to top)
    color: Theme.surface
    implicitHeight: Theme.tabBarHeight + Theme.safeBottom
    Accessible.role: Accessible.PageTabList
    Accessible.name: qsTr("Main navigation")

    Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Theme.separator }
    RowLayout {
        anchors.fill: parent
        anchors.bottomMargin: Theme.safeBottom
        anchors.leftMargin: Theme.safeLeft
        anchors.rightMargin: Theme.safeRight
        spacing: 0
        Repeater {
            model: root.tabs
            NavItem {
                required property var modelData
                required property int index
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: modelData.text
                glyph: modelData.glyph
                badge: modelData.badge || ""
                current: index === root.currentIndex
                onClicked: root.tabClicked(index)
            }
        }
    }
}
