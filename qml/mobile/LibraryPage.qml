// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../components"

// STUB (M1): replaced by M2's real Library page. Contract kept: page properties, filterKind/filterValue for openGroup(),
// scrollToTop() and focusSearch() for the active-tab re-tap.
Rectangle {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    property string filterKind: ""            // "" | "series" | "author"
    property string filterValue: ""
    color: Theme.window
    function scrollToTop() {}
    function focusSearch() {}
    TopBar {
        id: bar
        width: parent.width
        title: root.filterKind.length ? root.filterValue : qsTr("Library")
        showBack: root.filterKind.length > 0
        onBackClicked: root.win.handleBack()
        titleItem: root.filterKind.length ? null : switcher
        property LibrarySwitcher switcher: LibrarySwitcher { session: root.session; win: root.win }
    }
    Label { anchors.centerIn: parent; text: qsTr("Library (M2)"); color: Theme.secondaryText }
}
