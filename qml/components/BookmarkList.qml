// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "Fmt.js" as Fmt

// Bookmarks of the loaded book with an Add button. Desktop: right click menu, F2 renames,
// Delete removes. Phone (`touch`): 48 dp rows, a visible "more" button on every row opens the
// same menu (long press does too), the add button is full height.
ColumnLayout {
    id: root
    property QtObject player
    property bool touch: Theme.isMobile === true
    // notify(text, actionText, callback): the host's Undo notice (desktop undo bar, phone snackbar); null = delete without one
    property var notify: null
    function removeAt(row) {
        var b = player.bookmarks.get(row)
        var title = b ? String(b.title) : "", sec = b ? b.timeSec : 0
        player.removeBookmark(row)
        if (b && notify && typeof player.addBookmarkAt === "function")
            notify(qsTr("Bookmark deleted"), qsTr("Undo"), function () { player.addBookmarkAt(sec, title) })
    }
    readonly property bool hasBookmarks: player.bookmarks !== undefined && player.addBookmark !== undefined
                                         && player.removeBookmark !== undefined
    readonly property alias list: bl
    // rename the row's bookmark in place (the snackbar of the phone sheet uses this)
    function startEdit(row) {
        if (row < 0 || row >= bl.count) return
        bl.currentIndex = row
        bl.positionViewAtIndex(row, ListView.Contain)
        Qt.callLater(function () { if (bl.currentItem) bl.currentItem.startEdit() })
    }
    spacing: 6
    RowLayout {
        Layout.fillWidth: true
        Layout.leftMargin: 12; Layout.rightMargin: 4
        Label {
            textFormat: Text.PlainText
            text: qsTr("Bookmarks")
            font.bold: true
            font.pointSize: Theme.smallPt
            color: Theme.secondaryText
            Layout.fillWidth: true
            Accessible.role: Accessible.Heading
        }
        Button {
            visible: root.hasBookmarks
            text: qsTr("Add Bookmark")
            flat: true
            Layout.preferredHeight: root.touch ? 48 : implicitHeight
            hoverEnabled: !root.touch
            onClicked: root.player.addBookmark()
            Accessible.name: qsTr("Add bookmark at current position")
            ToolTip.visible: hovered && !root.touch; ToolTip.delay: 600; ToolTip.text: qsTr("Add bookmark at %1 (Ctrl+B)").arg(Fmt.clock(root.player.positionSec))
        }
    }
    ListView {
        id: bl
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumHeight: 90
        clip: true
        model: root.player.bookmarks
        keyNavigationEnabled: true
        activeFocusOnTab: true
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Bookmarks")
        Keys.onReturnPressed: if (currentItem && !currentItem.editing) root.player.seek(currentItem.timeSec)
        Keys.onDeletePressed: if (currentItem) root.removeAt(currentIndex)
        Keys.onPressed: event => { if (event.key === Qt.Key_F2 && currentItem) { currentItem.startEdit(); event.accepted = true } }
        Menu {
            id: bmMenu
            property int row: -1
            MenuItem { text: qsTr("Go to Bookmark"); onTriggered: root.player.seek(root.player.bookmarks.get(bmMenu.row).timeSec) }
            MenuItem { text: qsTr("Rename…"); onTriggered: { bl.currentIndex = bmMenu.row; bl.currentItem.startEdit() } }
            MenuSeparator {}
            MenuItem { text: qsTr("Delete"); onTriggered: root.removeAt(bmMenu.row) }
        }
        delegate: ItemDelegate {
            id: bm
            required property int index
            required property string title
            required property double timeSec
            property bool editing: false
            readonly property bool sel: ListView.isCurrentItem && bl.activeFocus
            function startEdit() { editing = true; editor.text = title; editor.forceActiveFocus(); editor.selectAll() }
            width: bl.width
            height: root.touch ? 48 : 34
            hoverEnabled: !root.touch
            leftPadding: 12; rightPadding: root.touch ? 0 : 6
            topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("Bookmark %1 at %2").arg(title).arg(Fmt.clock(timeSec))
            Accessible.selected: ListView.isCurrentItem
            onClicked: { bl.currentIndex = index; bl.forceActiveFocus(); root.player.seek(timeSec) }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: { bl.currentIndex = bm.index; bmMenu.row = bm.index; bmMenu.popup() }
            }
            onPressAndHold: if (root.touch) { bl.currentIndex = index; bmMenu.row = index; bmMenu.popup() }
            background: Rectangle {
                radius: 5
                color: bm.sel ? Theme.highlight : ((bm.hovered || (root.touch && bm.down)) ? Theme.hover : "transparent")
            }
            contentItem: RowLayout {
                spacing: 10
                Glyph { name: "bookmark"; Layout.preferredWidth: 15; Layout.preferredHeight: 15; color: bm.sel ? Theme.highlightedText : Theme.secondaryText }
                Label {
                    textFormat: Text.PlainText
                    visible: !bm.editing
                    Layout.fillWidth: true
                    text: bm.title; elide: Text.ElideRight
                    color: bm.sel ? Theme.highlightedText : Theme.text
                }
                TextField {
                    id: editor
                    objectName: "bookmarkName"
                    visible: bm.editing
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.touch ? 40 : 26
                    selectByMouse: true
                    Accessible.name: qsTr("Bookmark name")
                    onAccepted: { root.player.renameBookmark(bm.index, text); bm.editing = false; bl.forceActiveFocus() }
                    Keys.onEscapePressed: { bm.editing = false; bl.forceActiveFocus() }
                    onActiveFocusChanged: if (!activeFocus && bm.editing) bm.editing = false
                }
                Label {
                    textFormat: Text.PlainText
                    text: Fmt.clock(bm.timeSec)
                    color: bm.sel ? Qt.alpha(Theme.highlightedText, 0.85) : Theme.secondaryText
                    font.pointSize: Theme.smallPt; font.features: { "tnum": 1 }
                }
                GlyphButton {
                    visible: (bm.hovered || bm.sel) && !bm.editing && !root.touch
                    glyph: "close"; glyphSize: 12
                    implicitWidth: 26; implicitHeight: 26
                    tip: qsTr("Delete bookmark %1").arg(bm.title)
                    onClicked: root.removeAt(bm.index)
                }
                GlyphButton {
                    visible: root.touch && !bm.editing
                    touch: true
                    glyph: "more"; glyphSize: 20
                    tip: qsTr("More actions for bookmark %1").arg(bm.title)
                    onClicked: { bl.currentIndex = bm.index; bmMenu.row = bm.index; bmMenu.popup() }
                }
            }
        }
        Label {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: bl.count === 0
            width: parent.width - 32
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.hasBookmarks ? (root.touch ? qsTr("No bookmarks yet. Tap Add Bookmark to mark this spot.") : qsTr("No bookmarks yet. Press Ctrl+B to mark this spot.")) : qsTr("Bookmarks are not available yet.")
            color: Theme.secondaryText
        }
    }
}
