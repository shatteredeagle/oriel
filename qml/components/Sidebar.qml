// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Source list. `current` is a page key; emits navigate(key).
// One Tab stop: Up / Down move the selection, like a native source list.
// With more than one library a switcher button sits above the list.
Rectangle {
    id: root
    property string current: "library"
    property int bookCount: 0
    property int continueCount: 0
    property int downloadCount: -1
    property string serverLabel
    property string userLabel
    property var libraries: null            // model with roles id, name (session.libraries) or null
    property string currentLibraryId: ""
    readonly property int libraryCount: libraries ? libraries.count : 0
    readonly property string currentLibraryName: {
        for (var i = 0; i < libraryCount; ++i)
            if (libraries.get(i).id === currentLibraryId) return libraries.get(i).name
        return libraryCount > 0 ? libraries.get(0).name : ""
    }
    signal navigate(string key)
    signal selectLibrary(string id)
    color: Theme.sidebar
    implicitWidth: 212
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Sidebar")

    readonly property var items: [
        { key: "library",   label: qsTr("Library"),            group: "main" },
        { key: "continue",  label: qsTr("Continue Listening"), group: "main" },
        { key: "authors",   label: qsTr("Authors"),            group: "main" },
        { key: "series",    label: qsTr("Series"),             group: "main" },
        { key: "downloads", label: qsTr("Downloads"),          group: "device" },
        { key: "settings",  label: qsTr("Settings"),           group: "app" }
    ]
    function countFor(key) {
        return key === "library" ? bookCount : key === "continue" ? continueCount
             : key === "downloads" ? downloadCount : -1
    }
    function indexOfKey(k) { for (var i = 0; i < items.length; ++i) if (items[i].key === k) return i; return -1 }
    function openLibraryMenu() { libMenu.popup(libBtn, 0, libBtn.height + 2) }
    function closeLibraryMenu() { libMenu.close() }
    function step(d) {
        var i = Math.max(0, Math.min(items.length - 1, indexOfKey(current) + d))
        navigate(items[i].key)
    }

    // Right-hand hairline separating the source list from content
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.separator }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 10
        anchors.rightMargin: 11
        spacing: 2

        // library switcher: only when the server has more than one library
        AbstractButton {   // not Button: native styles refuse a custom contentItem
            id: libBtn
            visible: root.libraryCount > 1
            Layout.fillWidth: true
            Layout.bottomMargin: 8
            Accessible.name: qsTr("Library: %1. Switch library").arg(root.currentLibraryName)
            onClicked: libMenu.popup(0, height + 2)
            padding: 8
            background: Rectangle {
                radius: 4
                color: libBtn.hovered || libBtn.down ? Theme.hover : libBtn.palette.button
                border.width: libBtn.visualFocus ? 2 : 1
                border.color: libBtn.visualFocus ? Theme.highlight : Theme.separator
            }
            contentItem: RowLayout {
                spacing: 6
                Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: root.currentLibraryName; elide: Text.ElideRight; color: libBtn.palette.buttonText }
                Glyph { Layout.preferredWidth: 12; Layout.preferredHeight: 12; name: "down"; stroke: 2.2; color: libBtn.palette.buttonText }
            }
            Menu {
                id: libMenu
                Repeater {
                    model: root.libraries
                    MenuItem {
                        required property string id
                        required property string name
                        text: name
                        contentItem: Label {
                            text: parent.text; font: parent.font; textFormat: Text.PlainText; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter
                            color: parent.highlighted ? parent.palette.highlightedText : parent.palette.text   // server text: never rich text
                            Accessible.ignored: true
                        }
                        checkable: true
                        autoExclusive: true
                        checked: id === root.currentLibraryId
                        onTriggered: root.selectLibrary(id)
                    }
                }
            }
        }

        ListView {
            id: list
            Layout.fillWidth: true
            Layout.fillHeight: true
            model: root.items
            interactive: false
            spacing: 1
            activeFocusOnTab: true
            currentIndex: root.indexOfKey(root.current)
            Keys.onUpPressed: root.step(-1)
            Keys.onDownPressed: root.step(1)
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Sections")
            section.property: "group"
            section.delegate: Item {
                required property string section
                width: ListView.view.width
                height: section === "main" ? 0 : section === "device" ? 30 : 17
                visible: height > 0
                Label {
                    textFormat: Text.PlainText
                    visible: parent.section === "device"
                    anchors.left: parent.left; anchors.leftMargin: 8
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    text: qsTr("On this device")
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                    font.bold: true
                }
                Rectangle {
                    visible: parent.section === "app"
                    x: 8; width: parent.width - 16; height: 1
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                    color: Theme.separator
                }
            }
            delegate: SidebarRow {
                required property var modelData
                required property int index
                width: ListView.view.width
                key: modelData.key
                label: modelData.label
                count: root.countFor(modelData.key)
                selected: root.current === modelData.key
                showFocus: list.activeFocus && selected
                onClicked: { list.forceActiveFocus(); root.navigate(key) }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.topMargin: 6; Layout.bottomMargin: 2
            spacing: 0
            Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; Layout.bottomMargin: 8; color: Theme.separator }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.userLabel
                elide: Text.ElideRight
                font.pointSize: Theme.smallPt
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.serverLabel
                elide: Text.ElideMiddle
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
        }
    }
}
