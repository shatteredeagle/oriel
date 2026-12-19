// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// Library title with a dropdown (a bottom sheet), shown as a plain title unless the server has two or more libraries.
// Goes into TopBar.titleItem on the Library page:
//   TopBar { titleItem: LibrarySwitcher { session: win.session; win: win; fallbackTitle: qsTr("Library") } }
Item {
    id: root
    property QtObject session
    property var win                          // MobileWindow, for openSheet
    property string fallbackTitle: qsTr("Library")
    readonly property var libs: session && session.libraries !== undefined ? session.libraries : null
    readonly property int libraryCount: libs ? libs.count : 0
    readonly property bool switchable: libraryCount > 1
    readonly property string currentName: {
        for (var i = 0; i < libraryCount; ++i)
            if (libs.get(i).id === session.currentLibraryId) return libs.get(i).name
        return libraryCount > 0 ? libs.get(0).name : fallbackTitle
    }
    implicitHeight: Theme.touchMin

    AbstractButton {
        id: btn
        anchors.verticalCenter: parent.verticalCenter
        height: Theme.touchMin
        width: Math.min(parent.width, row.implicitWidth + 16)
        enabled: root.switchable
        Accessible.name: root.switchable ? qsTr("Library: %1. Switch library").arg(root.currentName) : root.currentName
        Accessible.role: root.switchable ? Accessible.Button : Accessible.Heading
        onClicked: root.win.openSheet(sheetC, {})
        contentItem: RowLayout {
            id: row
            spacing: 6
            Label {
                Layout.fillWidth: true
                text: root.currentName
                font.pointSize: Theme.titlePt * 0.9
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                color: Theme.text
                Accessible.ignored: true
            }
            Glyph { visible: root.switchable; Layout.preferredWidth: 14; Layout.preferredHeight: 14; name: "down"; stroke: 2.2; color: Theme.text }
        }
        background: Rectangle { radius: 8; color: btn.down ? Theme.hover : "transparent" }
    }

    Component {
        id: sheetC
        BottomSheet {
            id: sheet
            title: qsTr("Library")
            contentHeight: list.contentHeight
            ListView {
                id: list
                anchors.fill: parent
                model: root.libs
                interactive: contentHeight > height
                delegate: ItemDelegate {
                    required property string id
                    required property string name
                    width: ListView.view.width
                    height: Theme.touchMin + 8
                    leftPadding: Theme.gutter; rightPadding: Theme.gutter
                    highlighted: id === root.session.currentLibraryId
                    Accessible.name: highlighted ? qsTr("%1, current library").arg(name) : name
                    onClicked: { root.session.selectLibrary(id); sheet.close() }
                    contentItem: RowLayout {
                        Label { Layout.fillWidth: true; text: name; elide: Text.ElideRight; color: Theme.text; Accessible.ignored: true }
                        Glyph { visible: highlighted; Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "check"; color: Theme.highlight }
                    }
                    background: Rectangle { color: down ? Theme.hover : "transparent" }
                }
            }
        }
    }
}
