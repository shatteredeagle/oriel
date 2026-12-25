// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Page top bar, 56 dp plus the top safe-area inset (the bar draws behind the status bar). Pages use it:
//
//   TopBar { title: qsTr("Downloads"); showBack: stack.depth > 1; onBackClicked: ...
//            Item { ... trailing buttons ... } }       // children go to the right end
//
// `titleItem` can replace the plain title (the Library page draws its own title with the library drop-down, opening LibrarySheet). Nothing essential
// lives only here: search and sort are the only top-bar actions (4.8).
Rectangle {
    id: root
    property string title: ""
    property bool showBack: false
    property Item titleItem: null            // optional custom title; replaces the label
    default property alias trailing: trailingRow.data
    signal backClicked()
    color: Theme.window
    implicitHeight: Theme.topBarHeight + Theme.safeTop
    Accessible.role: Accessible.ToolBar
    Accessible.name: title.length ? title : qsTr("Toolbar")

    RowLayout {
        anchors.fill: parent
        anchors.topMargin: Theme.safeTop
        anchors.leftMargin: root.showBack ? 4 : Theme.gutter
        anchors.rightMargin: 4
        spacing: 4
        IconButton {
            visible: root.showBack
            glyph: "arrow-left"; tip: qsTr("Back")
            onClicked: root.backClicked()
        }
        Label {
            textFormat: Text.PlainText
            id: plain
            visible: root.titleItem === null
            Layout.fillWidth: true
            text: root.title
            textFormat: Text.PlainText
            font.pointSize: Theme.titlePt * 0.9
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            color: Theme.text
            Accessible.role: Accessible.Heading
        }
        Item {
            id: custom
            visible: root.titleItem !== null
            Layout.fillWidth: true
            Layout.preferredHeight: Theme.touchMin
            children: root.titleItem ? [root.titleItem] : []
            Binding { target: root.titleItem; property: "width"; value: custom.width; when: root.titleItem !== null }
            Binding { target: root.titleItem; property: "height"; value: custom.height; when: root.titleItem !== null }
        }
        Row { id: trailingRow; spacing: 0; Layout.alignment: Qt.AlignVCenter }
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
}
