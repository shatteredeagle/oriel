// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// Generic bottom sheet (android-design.md 4.8: sheets come from the bottom and close by swipe down or back).
// Root type of every sheet (SortSheet, BookSheet, SpeedSheet, ...). Opened through MobileWindow.openSheet(component, props),
// which parents it to the sheet host, calls open() and destroys it after `closed`. Content goes in as children:
//
//   BottomSheet { title: qsTr("Sort by"); contentHeight: col.implicitHeight
//       Column { id: col; width: parent.width; ... } }
//
// Children are laid out under the handle and title, inside the safe area. Give the sheet `contentHeight` (the natural
// height of its content) unless the content is a view that should fill: then set `fullScreen: true` or a
// `contentHeight` of your own. Scrim tap, swipe down on the handle area and the system back key all close it.
Item {
    id: root
    anchors.fill: parent
    default property alias content: body.data
    property string title: ""
    property bool fullScreen: false          // fills the window below the top safe area (Now Playing)
    property real maxHeightFraction: 0.9
    property real contentHeight: -1          // natural content height; -1: measured from the children
    readonly property bool isOpen: shown
    property bool shown: false
    // a full-screen sheet has no handle row of its own: its content brings one (otherwise an empty strip shows under the status bar)
    readonly property real headerHeight: fullScreen ? 0 : 24 + (title.length ? Theme.touchMin - 8 : 0)
    readonly property real panelHeight: fullScreen ? height - Theme.safeTop
        : Math.min(height * maxHeightFraction, headerHeight + (contentHeight >= 0 ? contentHeight : body.childrenRect.height) + Theme.safeBottom + 8)
    signal closed()
    signal opened()

    visible: false
    z: 10
    focus: false
    Accessible.role: Accessible.Dialog
    Accessible.name: title.length ? title : qsTr("Sheet")

    function open() {
        visible = true; shown = true
        panel.forceActiveFocus()
    }
    function close() { if (shown) shown = false }

    // scrim: tapping it closes the sheet
    Rectangle {
        id: scrim
        anchors.fill: parent
        color: Theme.scrim
        opacity: root.shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: 150 } }
        TapHandler { onTapped: root.close(); gesturePolicy: TapHandler.ReleaseWithinBounds }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Close")
        Accessible.onPressAction: root.close()
    }

    Rectangle {
        id: panel
        width: parent.width
        height: root.panelHeight
        y: root.shown ? parent.height - height + dragOffset : parent.height
        property real dragOffset: 0
        color: Theme.surface
        radius: root.fullScreen ? 0 : Theme.sheetRadius
        border.width: 1
        border.color: Theme.separator
        Behavior on y {
            enabled: !drag.active
            NumberAnimation {
                duration: 180; easing.type: Easing.OutCubic
                onRunningChanged: if (!running) {
                    if (root.shown) root.opened()
                    else { root.visible = false; root.closed() }
                }
            }
        }
        // square the bottom edge so a rounded sheet does not show the window colour under its corners
        Rectangle { visible: !root.fullScreen; anchors.bottom: parent.bottom; width: parent.width; height: parent.radius; color: parent.color }
        Keys.onEscapePressed: root.close()
        Keys.onBackPressed: root.close()

        // handle and title: the drag zone
        Item {
            id: head
            width: parent.width
            height: root.headerHeight
            Rectangle {
                visible: !root.fullScreen
                width: 36; height: 4; radius: 2
                anchors.horizontalCenter: parent.horizontalCenter
                y: 10
                color: Theme.separator
            }
            Label {
                textFormat: Text.PlainText
                visible: root.title.length > 0
                anchors.left: parent.left; anchors.right: parent.right
                anchors.leftMargin: Theme.gutter; anchors.rightMargin: Theme.gutter
                y: 22
                text: root.title
                textFormat: Text.PlainText
                font.pointSize: Theme.basePt * 1.15
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
            }
            DragHandler {
                id: drag
                target: null
                xAxis.enabled: false
                yAxis.minimum: 0
                onTranslationChanged: panel.dragOffset = Math.max(0, translation.y)
                onActiveChanged: if (!active) {
                    if (panel.dragOffset > panel.height * 0.25) root.close()
                    panel.dragOffset = 0
                }
            }
            // a plain tap on the handle closes too: a one-handed route that needs no swipe
            TapHandler { onTapped: root.close() }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Close sheet")
            Accessible.onPressAction: root.close()
        }
        Item {
            id: body
            anchors.top: head.bottom
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.safeBottom
            width: parent.width
            clip: true
        }
    }
}
