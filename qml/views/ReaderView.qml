// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The ebook reader. All logic is in `reader` (abp::ReaderController, or mock/MockReader.qml): this file only shows the
// current page image, the chapter list and the display options, and forwards taps, swipes and keys.
Rectangle {
    id: root
    property QtObject reader
    property QtObject library              // may be null; only used for "Mark as finished"
    property var notify: null              // (text, actionText, callback) -> the window's Undo notice
    // remove a bookmark or highlight, with Undo when the host shows notices
    function removeAnnotation(id, isHighlight) {
        if (isHighlight) reader.removeHighlight(id); else reader.removeBookmark(id)
        if (notify && typeof reader.restoreRemoved === "function")
            notify(isHighlight ? qsTr("Highlight removed") : qsTr("Bookmark removed"), qsTr("Undo"), function () { reader.restoreRemoved(id) })
    }
    property bool darkChrome: Theme.isDark
    signal closeRequested()
    signal markFinishedRequested(string itemId, bool finished, string title)   // the ebook item being read; the window resolves its entry
    property int _rev: 0
    readonly property string ebookItem: ready && typeof reader.currentEbookId === "function" ? reader.currentEbookId() : ""
    readonly property bool canMark: library !== null && typeof library.markFinished === "function" && ebookItem.length > 0
    readonly property bool bookFinished: { _rev; return canMark && typeof library.isFinishedBook === "function" && library.isFinishedBook(ebookItem) }
    Connections {
        target: root.library
        ignoreUnknownSignals: true
        function onDataChanged() { root._rev++ }
        function onModelReset() { root._rev++ }
        function onRowsInserted() { root._rev++ }
    }
    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Reader")

    readonly property bool ready: reader !== null && reader.isOpen
    readonly property bool ebookOnly: reader !== null && reader.ebookOnly === true     // no audio: a plain ebook
    // lets the render harness and tests read what the page area measures
    readonly property alias stage: stage
    readonly property alias moreMenu: moreMenu     // test hook: the "More" menu (Mark as finished)
    objectName: "readerView"
    property bool searchOpen: false
    property string externalUrl: ""
    property string footnoteText: ""
    property string editingHighlight: ""

    function openSearch() {
        searchOpen = true
        searchField.forceActiveFocus()
        searchField.selectAll()
    }
    function closeSearch() {
        searchOpen = false
        searchTimer.stop()
        resultsPopup.close()
        if (reader) reader.clearSearch()
        searchField.text = ""
    }
    function runSearch() {
        searchTimer.stop()
        if (!reader) return
        reader.search(searchField.text)
        if (searchField.text.trim().length >= 2) resultsPopup.open()
    }
    // One click or tap on the page (the stage knows the double-click wait and the left 30% rule).
    function pageTapped(x, y, count) { stage.pageTapped(x, y, count) }
    function saveHighlight(note) { if (reader) reader.addHighlight(note) }

    function syncViewport() { stage.syncViewport() }
    onVisibleChanged: {
        if (!reader) return
        if (visible) { syncViewport(); reader.openReader() } else reader.closeReader()
    }
    Binding { target: root.reader; property: "systemDark"; value: Theme.isDark; when: root.reader !== null }
    // the desktop reader offers the layout modes (spread, scroll); the phone's reader page never turns this on
    Binding { target: root.reader; property: "modesEnabled"; value: true; when: root.reader !== null }
    readonly property string mode: reader && reader.effectiveMode !== undefined ? reader.effectiveMode : "paged"

    // ---- keyboard. Page keys act only while the reader is showing a book, no text field is being typed in, and no popup has the keys.
    readonly property Item focusItem: Window.window ? Window.window.activeFocusItem : null
    readonly property bool typing: focusItem !== null && focusItem.cursorPosition !== undefined
    readonly property bool onButton: focusItem !== null && focusItem.checkable !== undefined   // Space presses a focused button
    readonly property bool popupOpen: tocPopup.opened || displayPopup.opened || notePopup.opened || hlPopup.opened
                                      || linkPopup.opened || notePreview.opened || helpPopup.opened
    // right-to-left book in a paged layout: Left and Right swap (scroll mode has no page sides, so nothing swaps there)
    readonly property bool mirror: reader !== null && reader.rtl === true && mode !== "scroll"
    readonly property bool keysLive: visible && ready && !typing && !popupOpen
    readonly property bool speaking: reader !== null && reader.tts !== undefined && reader.tts !== null && reader.tts.active === true
    // Space is play/pause everywhere (the player owns it); the reader never uses it to turn pages
    // chapter keys that the player also uses (Ctrl+Left/Right, [ ]) belong to the reader only for a plain ebook
    readonly property bool chapterKeys: keysLive && ebookOnly
    readonly property var shortcutList: [
        { keys: qsTr("Left, Right, Page Up, Page Down"), what: qsTr("Previous or next page (a screenful when scrolling); Left and Right swap in right-to-left books") },
        { keys: qsTr("Space"), what: qsTr("Play or pause the audiobook (the same everywhere)") },
        { keys: qsTr("Up, Down"), what: qsTr("Scroll a few lines (scroll mode); previous or next page (paged)") },
        { keys: qsTr("Home, End"), what: qsTr("Start or end of the chapter") },
        { keys: qsTr("Ctrl+Home, Ctrl+End"), what: qsTr("Start or end of the book") },
        { keys: qsTr("Ctrl+Left, Ctrl+Right, [ and ]"), what: qsTr("Previous or next chapter (plain ebooks; with an audiobook use P and N)") },
        { keys: qsTr("Ctrl+F, F3, Shift+F3"), what: qsTr("Search, next match, previous match") },
        { keys: qsTr("Ctrl+B"), what: qsTr("Bookmark this page") },
        { keys: qsTr("Alt+Left"), what: qsTr("Back to where you were after a link") },
        { keys: qsTr("Ctrl+C"), what: qsTr("Copy the selected text") },
        { keys: qsTr("Ctrl+Plus, Ctrl+Minus"), what: qsTr("Larger or smaller text") },
        { keys: qsTr("? or F1"), what: qsTr("This list") },
        { keys: qsTr("Escape"), what: qsTr("Close search, clear the selection, then leave the reader") }
    ]
    function showShortcuts() { helpPopup.open() }

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // ---- toolbar
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Layout.leftMargin: 8; Layout.rightMargin: 8
            spacing: 6
            Button {
                text: root.ebookOnly ? qsTr("Library") : qsTr("Now Playing")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                onClicked: root.closeRequested()
                Accessible.name: root.ebookOnly ? qsTr("Back to the library") : qsTr("Back to Now Playing")
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: root.reader ? root.reader.chapterTitle : ""
                elide: Text.ElideRight
                font.bold: true
                Accessible.role: Accessible.Heading
            }
            ReaderListen { id: listenBtn; reader: root.reader }   // text-to-speech: its own file
            Button {
                id: backBtn
                text: qsTr("Back")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                visible: root.ready && root.reader.canGoBack
                onClicked: root.reader.goBack()
                Accessible.name: qsTr("Go back to where you were")
            }
            Button {
                id: searchBtn
                text: qsTr("Search")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.ready
                highlighted: root.searchOpen
                onClicked: root.searchOpen ? root.closeSearch() : root.openSearch()
                Accessible.name: qsTr("Search in the book")
            }
            Button {
                id: bookmarkBtn
                text: root.ready && root.reader.pageBookmarked ? qsTr("Bookmarked") : qsTr("Bookmark")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.ready && root.reader.canAnnotate
                highlighted: root.ready && root.reader.pageBookmarked
                onClicked: root.reader.toggleBookmark()
                Accessible.name: root.ready && root.reader.pageBookmarked ? qsTr("Remove the bookmark from this page") : qsTr("Bookmark this page")
            }
            Button {
                id: tocBtn
                text: qsTr("Contents")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.ready
                onClicked: tocPopup.opened ? tocPopup.close() : tocPopup.open()
                Accessible.name: qsTr("Chapter list")
            }
            Button {
                id: aaBtn
                text: qsTr("Aa")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.reader !== null
                onClicked: displayPopup.opened ? displayPopup.close() : displayPopup.open()
                Accessible.name: qsTr("Text size, theme and layout")
            }
            Button {
                id: moreBtn
                objectName: "readerMore"
                text: qsTr("More")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                visible: root.canMark || (root.reader !== null && root.reader.canGoToStart === true)
                onClicked: moreMenu.popup(moreBtn, 0, moreBtn.height)
                Accessible.name: qsTr("More actions for this book")
            }
            Menu {
                id: moreMenu
                MenuItem {
                    objectName: "readerStartOfStory"
                    text: qsTr("Start of story")
                    enabled: root.reader !== null && root.reader.canGoToStart === true
                    onTriggered: root.reader.goToStart()
                }
                MenuItem {
                    objectName: "readerMarkFinished"
                    text: root.bookFinished ? qsTr("Mark as not finished") : qsTr("Mark as finished")
                    onTriggered: root.markFinishedRequested(root.ebookItem, !root.bookFinished, "")
                }
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }

        // ---- search bar (Ctrl+F)
        RowLayout {
            id: searchRow
            Layout.fillWidth: true
            Layout.preferredHeight: root.searchOpen ? 40 : 0
            Layout.leftMargin: 8; Layout.rightMargin: 8
            visible: root.searchOpen
            spacing: 6
            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("Search in the book")
                selectByMouse: true
                onTextChanged: { if (root.searchOpen) searchTimer.restart() }
                onAccepted: {
                    if (searchTimer.running || root.reader.searchQuery !== text) root.runSearch()
                    else if (root.reader.searchCount > 0) root.reader.nextMatch()
                }
                Keys.onPressed: event => {
                    if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ShiftModifier)) {
                        root.reader.prevMatch(); event.accepted = true
                    }
                }
                Accessible.name: qsTr("Search text")
            }
            Label {
                textFormat: Text.PlainText
                text: !root.reader ? "" : root.reader.searchRunning ? qsTr("Searching…")
                    : root.reader.searchQuery.length < 2 ? ""
                    : root.reader.searchCount === 0 ? qsTr("No matches")
                    : root.reader.searchCurrent >= 0 ? qsTr("%1 of %2").arg(root.reader.searchCurrent + 1).arg(root.reader.searchCount)
                    : root.reader.searchTruncated ? qsTr("%1+ matches").arg(root.reader.searchCount) : qsTr("%1 matches").arg(root.reader.searchCount)
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
            Button {
                text: qsTr("List")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.reader !== null && root.reader.searchCount > 0
                onClicked: resultsPopup.opened ? resultsPopup.close() : resultsPopup.open()
                Accessible.name: qsTr("Show all matches")
            }
            Button {
                text: qsTr("Previous")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.reader !== null && root.reader.searchCount > 0
                onClicked: root.reader.prevMatch()
                Accessible.name: qsTr("Previous match")
            }
            Button {
                text: qsTr("Next")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                enabled: root.reader !== null && root.reader.searchCount > 0
                onClicked: root.reader.nextMatch()
                Accessible.name: qsTr("Next match")
            }
            Button {
                text: qsTr("Close")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                onClicked: root.closeSearch()
                Accessible.name: qsTr("Close search")
            }
        }
        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: root.searchOpen ? 1 : 0; visible: root.searchOpen; color: Theme.separator }

        // ---- page
        Rectangle {
            id: pageBg
            Layout.fillWidth: true
            Layout.fillHeight: true
            color: root.reader ? root.reader.pageColor : Theme.base
            clip: true

            ReaderStage {
                id: stage
                reader: root.reader
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                anchors.topMargin: 20; anchors.bottomMargin: 16
                // a spread needs room for two columns; narrower than that the reader keeps one page (reader.effectiveMode)
                readonly property real avail: parent.width - 40
                readonly property bool wide: root.reader !== null && root.reader.layoutMode === "spread" && root.reader.spreadMinWidth !== undefined
                                             && avail >= root.reader.spreadMinWidth
                width: Math.max(120, Math.min(avail, wide ? 1400 : 720))
                speakPage: true      // a desktop screen reader reads the page text too (R3U-19a)
                animation: root.reader && root.reader.pageTurnAnimation !== undefined ? root.reader.pageTurnAnimation : "none"
            }

            // scroll mode: where you are in the chapter; drag it to move
            ScrollBar {
                id: scrollBar
                visible: root.ready && root.mode === "scroll" && root.reader.scrollSize < 1
                orientation: Qt.Vertical
                policy: ScrollBar.AlwaysOn
                anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.right: parent.right
                size: root.reader ? root.reader.scrollSize : 1
                onPositionChanged: if (pressed && size < 1) root.reader.scrollToFraction(position / (1 - size))
                Binding { target: scrollBar; property: "position"; value: root.reader ? root.reader.scrollPosition * (1 - root.reader.scrollSize) : 0; when: !scrollBar.pressed; restoreMode: Binding.RestoreNone }
                Accessible.name: qsTr("Position in the chapter")
            }

            // what you can do with the selected text
            Row {
                id: selectionBar
                visible: root.ready && root.reader.hasSelection && !stage.selectionDragging && sr.height > 0
                spacing: 4
                readonly property rect sr: root.reader ? root.reader.selectionRect : Qt.rect(0, 0, 0, 0)
                x: Math.max(4, Math.min(pageBg.width - width - 4, stage.x + sr.x))
                y: Math.max(4, Math.min(pageBg.height - height - 4, sr.y + stage.y - height - 6 < 4 ? sr.y + sr.height + stage.y + 6 : sr.y + stage.y - height - 6))
                z: 5
                Button {
                    text: qsTr("Copy")
                    onClicked: { root.reader.copySelection(); root.reader.clearSelection() }
                    Accessible.name: qsTr("Copy the selected text")
                }
                Button {
                    text: qsTr("Highlight")
                    enabled: root.reader && root.reader.canAnnotate
                    onClicked: root.saveHighlight("")
                    Accessible.name: qsTr("Highlight the selected text")
                }
                Button {
                    text: qsTr("Add note")
                    enabled: root.reader && root.reader.canAnnotate
                    onClicked: { noteField.text = ""; notePopup.open() }
                    Accessible.name: qsTr("Highlight the selected text and add a note")
                }
            }

            // a chapter is being built in the background (R3S-6): the page is covered by the placeholder until it is ready
            Rectangle {
                objectName: "chapterLoadingCover"
                anchors.fill: parent
                visible: root.ready && root.reader.chapterLoading === true
                color: root.reader ? root.reader.pageColor : Theme.base
            }
            // opening, errors, loading a chapter
            Column {
                anchors.centerIn: parent
                spacing: 10
                visible: !root.ready || root.reader.chapterLoading === true
                BusyIndicator { anchors.horizontalCenter: parent.horizontalCenter; running: root.reader !== null && (root.reader.busy || root.reader.chapterLoading === true); visible: running }
                Label {
                    textFormat: Text.PlainText
                    width: Math.min(360, pageBg.width - 40)
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: root.ready ? qsTr("Loading chapter…") : root.reader && root.reader.status.length ? root.reader.status : qsTr("Opening the book…")
                    color: root.reader ? root.reader.textColor : Theme.text
                }
                Button {
                    objectName: "readerRetry"
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: root.reader !== null && root.reader.failed === true
                    text: qsTr("Retry")
                    onClicked: root.reader.retry()
                    Accessible.name: qsTr("Try opening the book again")
                }
            }
        }

        Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator }
        // ---- footer
        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: 44
            Layout.leftMargin: 12; Layout.rightMargin: 12
            spacing: 8
            Label {
                textFormat: Text.PlainText
                text: !root.ready ? "" : root.reader.frontMatter === true ? qsTr("Front matter · Page %1 of %2").arg(root.reader.page + 1).arg(root.reader.pageCount) : qsTr("Page %1 of %2").arg(root.reader.page + 1).arg(root.reader.pageCount)
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
            Label {
                textFormat: Text.PlainText
                visible: root.ready && root.reader.warning !== undefined && root.reader.warning.length > 0
                text: root.reader && root.reader.warning ? root.reader.warning : ""
                color: Theme.error
                font.pointSize: Theme.smallPt
                elide: Text.ElideRight
                Layout.maximumWidth: 360
            }
            Label {
                textFormat: Text.PlainText
                visible: root.ready && root.ebookOnly
                text: qsTr("%1% read").arg(Math.round(root.reader.readProgress * 100))
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
            Label {
                textFormat: Text.PlainText
                visible: root.ready && root.reader.following
                text: qsTr("Following the audio")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Label {
                textFormat: Text.PlainText
                id: gapNote
                readonly property bool shown: root.ready && !root.ebookOnly && root.reader.following && root.reader.audioInGap === true
                opacity: shown ? 1 : 0
                visible: opacity > 0
                text: qsTr("Audio not in text here — holding your place")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.italic: true
                elide: Text.ElideRight
                Layout.maximumWidth: 360
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Audio not in text here, holding your place")
                Behavior on opacity { NumberAnimation { duration: Theme.ms(150) } }
            }
            Item { Layout.fillWidth: true }
            Button {
                id: jumpBtn
                visible: root.ready && !root.ebookOnly && !root.reader.following
                text: qsTr("Jump to audio")
                highlighted: true
                onClicked: root.reader.jumpToAudio()
                Accessible.name: qsTr("Jump to the page the audiobook is on")
            }
            Button {
                id: playHereBtn
                visible: root.ready && !root.ebookOnly
                enabled: root.ready && root.reader.canPlayFromHere
                text: qsTr("Play from here")
                onClicked: root.reader.playFromHere()
                Accessible.name: qsTr("Play the audiobook from the top of this page")
            }
        }
    }

    // arrows and page keys, only while this page is the one showing
    // right-to-left books (reader.rtl): the arrow keys are mirrored, Left turns forward and Right back; Page Up / Down keep their meaning
    Shortcut { sequences: ["Left"]; enabled: root.keysLive; onActivated: { if (root.mirror) root.reader.nextPage(); else root.reader.prevPage() } }
    Shortcut { sequences: ["Right"]; enabled: root.keysLive; onActivated: { if (root.mirror) root.reader.prevPage(); else root.reader.nextPage() } }
    Shortcut { sequences: ["PgUp"]; enabled: root.keysLive; onActivated: root.reader.prevPage() }
    Shortcut { sequences: ["PgDown"]; enabled: root.keysLive; onActivated: root.reader.nextPage() }
    Shortcut { sequences: ["Up"]; enabled: root.keysLive; onActivated: { if (root.mode === "scroll") root.reader.scrollLines(-3); else root.reader.prevPage() } }
    Shortcut { sequences: ["Down"]; enabled: root.keysLive; onActivated: { if (root.mode === "scroll") root.reader.scrollLines(3); else root.reader.nextPage() } }
    Shortcut { sequences: ["Home"]; enabled: root.keysLive; onActivated: root.reader.chapterStart() }
    Shortcut { sequences: ["End"]; enabled: root.keysLive; onActivated: root.reader.chapterEnd() }
    Shortcut { sequences: ["Ctrl+Home"]; enabled: root.keysLive; onActivated: root.reader.bookStart() }
    Shortcut { sequences: ["Ctrl+End"]; enabled: root.keysLive; onActivated: root.reader.bookEnd() }
    Shortcut { sequences: ["Ctrl+Left"]; enabled: root.chapterKeys; onActivated: { if (root.mirror) root.reader.nextChapter(); else root.reader.prevChapter() } }
    Shortcut { sequences: ["Ctrl+Right"]; enabled: root.chapterKeys; onActivated: { if (root.mirror) root.reader.prevChapter(); else root.reader.nextChapter() } }
    Shortcut { sequences: ["["]; enabled: root.chapterKeys; onActivated: root.reader.prevChapter() }
    Shortcut { sequences: ["]"]; enabled: root.chapterKeys; onActivated: root.reader.nextChapter() }
    Shortcut { sequences: ["?", "F1"]; enabled: root.visible && root.ready && !root.typing; onActivated: root.showShortcuts() }
    Shortcut { sequences: ["Ctrl+="]; enabled: root.visible && root.reader !== null; onActivated: root.reader.stepFont(1) }
    Shortcut { sequences: ["Ctrl+-"]; enabled: root.visible && root.reader !== null; onActivated: root.reader.stepFont(-1) }
    Shortcut { sequences: [StandardKey.Find]; enabled: root.visible && root.ready; onActivated: root.openSearch() }
    Shortcut { sequences: ["F3", "Ctrl+G"]; enabled: root.visible && root.ready && root.reader.searchCount > 0; onActivated: root.reader.nextMatch() }
    Shortcut { sequences: ["Shift+F3", "Ctrl+Shift+G"]; enabled: root.visible && root.ready && root.reader.searchCount > 0; onActivated: root.reader.prevMatch() }
    Shortcut { sequences: [StandardKey.Copy]; enabled: root.visible && root.ready && root.reader.hasSelection && !searchField.activeFocus; onActivated: { root.reader.copySelection() } }
    Shortcut { sequences: ["Alt+Left"]; enabled: root.visible && root.ready && root.reader.canGoBack; onActivated: root.reader.goBack() }
    Shortcut { sequences: ["Ctrl+B"]; enabled: root.visible && root.ready && root.reader.canAnnotate; onActivated: root.reader.toggleBookmark() }
    Shortcut {
        sequences: ["Escape"]
        enabled: root.visible && !root.popupOpen      // an open popup closes itself on Escape
        onActivated: {
            if (root.searchOpen) root.closeSearch()
            else if (root.reader && root.reader.hasSelection) root.reader.clearSelection()
            else root.closeRequested()
        }
    }
    Connections {
        target: root.reader
        ignoreUnknownSignals: true
        function onExternalLinkRequested(url) { root.externalUrl = url; linkPopup.open() }
        function onFootnoteRequested(text) { root.footnoteText = text; notePreview.open() }
        function onHighlightActivated(id) { root.editingHighlight = id; hlPopup.open() }
    }
    Timer { id: searchTimer; interval: 280; onTriggered: root.runSearch() }

    Popup {
        id: tocPopup
        parent: Overlay.overlay
        x: Math.max(8, root.mapToItem(null, root.width - width - 8, 0).x)
        y: root.mapToItem(null, 0, 46).y
        width: Math.min(380, root.width - 16)
        height: Math.min(480, root.height - 60)
        padding: 4
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        function showTab(i) { tabs.currentIndex = i; open() }
        ColumnLayout {
            anchors.fill: parent
            spacing: 4
            TabBar {
                id: tabs
                Layout.fillWidth: true
                TabButton {
                    text: qsTr("Chapters")
                    Accessible.name: qsTr("Chapters tab")
                }
                TabButton {
                    text: qsTr("Bookmarks")
                    Accessible.name: qsTr("Bookmarks tab")
                }
                TabButton {
                    text: qsTr("Highlights")
                    Accessible.name: qsTr("Highlights tab")
                }
            }
            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: tabs.currentIndex
                ListView {
                    id: tocList
                    clip: true
                    model: root.reader ? root.reader.toc : []
                    ScrollBar.vertical: ScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Chapters")
                    onVisibleChanged: if (visible) {
                        for (var i = 0; i < count; ++i)
                            if (root.reader.toc[i].spine === root.reader.chapterSpine) { positionViewAtIndex(i, ListView.Center); break }
                    }
                    delegate: ItemDelegate {
                        id: row
                        required property int index
                        required property var modelData
                        readonly property bool current: modelData.spine === root.reader.chapterSpine
                        width: tocList.width
                        height: 34
                        leftPadding: 10 + 14 * Math.min(2, modelData.level)
                        text: modelData.title
                        contentItem: Label { textFormat: Text.PlainText; text: row.text; elide: Text.ElideRight; verticalAlignment: Text.AlignVCenter; font: row.font; color: row.palette.windowText }
                        font.bold: current
                        highlighted: current
                        Accessible.name: qsTr("Go to %1").arg(modelData.title)
                        onClicked: { root.reader.goToToc(index); tocPopup.close() }
                    }
                }
                ListView {
                    id: bookmarkList
                    clip: true
                    model: root.reader ? root.reader.bookmarks : []
                    ScrollBar.vertical: ScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Bookmarks")
                    Label {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: bookmarkList.count === 0
                        text: qsTr("No bookmarks yet. Use Bookmark in the toolbar (Ctrl+B) to mark a page.")
                        color: Theme.secondaryText
                    }
                    delegate: ItemDelegate {
                        id: bmRow
                        required property var modelData
                        width: bookmarkList.width
                        height: 54
                        Accessible.name: qsTr("Go to bookmark in %1: %2").arg(modelData.chapter).arg(modelData.snippet)
                        onClicked: { root.reader.goToBookmark(modelData.id); tocPopup.close() }
                        contentItem: Column {
                            spacing: 2
                            Label { textFormat: Text.PlainText; width: bmRow.width - 90; text: bmRow.modelData.chapter; font.bold: true; elide: Text.ElideRight }
                            Label { textFormat: Text.PlainText; width: bmRow.width - 90; text: bmRow.modelData.snippet; color: Theme.secondaryText; font.pointSize: Theme.smallPt; elide: Text.ElideRight }
                        }
                        Button {
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Remove"); flat: true
                            onClicked: root.removeAnnotation(bmRow.modelData.id, false)
                            Accessible.name: qsTr("Remove this bookmark")
                        }
                    }
                }
                ListView {
                    id: highlightList
                    clip: true
                    model: root.reader ? root.reader.highlights : []
                    ScrollBar.vertical: ScrollBar {}
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Highlights")
                    Label {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: parent.width - 32
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: highlightList.count === 0
                        text: qsTr("No highlights yet. Select text on the page and choose Highlight.")
                        color: Theme.secondaryText
                    }
                    delegate: ItemDelegate {
                        id: hlRow
                        required property var modelData
                        width: highlightList.width
                        height: 72
                        Accessible.name: qsTr("Go to highlight in %1: %2").arg(modelData.chapter).arg(modelData.text)
                        onClicked: { root.reader.goToHighlight(modelData.id); tocPopup.close() }
                        contentItem: Column {
                            spacing: 2
                            Label { textFormat: Text.PlainText; width: hlRow.width - 90; text: hlRow.modelData.chapter; font.bold: true; elide: Text.ElideRight }
                            Label { textFormat: Text.PlainText; width: hlRow.width - 90; text: hlRow.modelData.text; maximumLineCount: 2; wrapMode: Text.Wrap; elide: Text.ElideRight; font.pointSize: Theme.smallPt }
                            Label { textFormat: Text.PlainText; width: hlRow.width - 90; visible: hlRow.modelData.note.length > 0; text: hlRow.modelData.note; color: Theme.secondaryText; font.italic: true; font.pointSize: Theme.smallPt; elide: Text.ElideRight }
                        }
                        Button {
                            anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Remove"); flat: true
                            onClicked: root.removeAnnotation(hlRow.modelData.id, true)
                            Accessible.name: qsTr("Remove this highlight")
                        }
                    }
                }
            }
        }
    }

    // all search matches: chapter and a snippet; a click jumps to the match
    Popup {
        id: resultsPopup
        parent: Overlay.overlay
        x: Math.max(8, root.mapToItem(null, 8, 0).x)
        y: root.mapToItem(null, 0, 88).y
        width: Math.min(480, root.width - 16)
        height: Math.min(420, root.height - 110)
        padding: 4
        modal: false
        focus: false
        closePolicy: Popup.CloseOnEscape
        ListView {
            id: resultList
            anchors.fill: parent
            clip: true
            model: root.reader ? root.reader.searchResults : []
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Search results")
            delegate: ItemDelegate {
                id: resRow
                required property var modelData
                width: resultList.width
                height: 54
                highlighted: root.reader && root.reader.searchCurrent === modelData.index
                Accessible.name: qsTr("Go to match in %1").arg(modelData.chapter)
                onClicked: { root.reader.goToMatch(modelData.index); resultsPopup.close() }
                contentItem: Column {
                    spacing: 2
                    Label { textFormat: Text.PlainText; width: resRow.width - 24; text: resRow.modelData.chapter; font.bold: true; font.pointSize: Theme.smallPt; elide: Text.ElideRight }
                    Label { width: resRow.width - 24; text: resRow.modelData.html; textFormat: Text.StyledText; elide: Text.ElideRight; maximumLineCount: 1 }
                }
            }
        }
    }

    // a footnote shows where it is, without leaving the page
    Popup {
        id: notePreview
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, root.width - 32)
        padding: 14
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.footnoteText
                wrapMode: Text.Wrap
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Footnote: %1").arg(root.footnoteText)
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Go to note")
                    onClicked: { notePreview.close(); root.reader.jumpToFootnote() }
                    Accessible.name: qsTr("Go to where the note is in the book")
                }
                Button {
                    text: qsTr("Close")
                    highlighted: true
                    onClicked: notePreview.close()
                    Accessible.name: qsTr("Close the footnote")
                }
            }
        }
    }

    // external links open in the system browser only after this question
    Popup {
        id: linkPopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(440, root.width - 32)
        padding: 14
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Open this link in your web browser?"); font.bold: true; wrapMode: Text.Wrap }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.externalUrl
                wrapMode: Text.WrapAnywhere
                color: Theme.secondaryText
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Address: %1").arg(root.externalUrl)
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    onClicked: linkPopup.close()
                    Accessible.name: qsTr("Do not open the link")
                }
                Button {
                    text: qsTr("Open")
                    highlighted: true
                    onClicked: { var u = root.externalUrl; linkPopup.close(); root.reader.openExternal(u) }
                    Accessible.name: qsTr("Open the link in the web browser")
                }
            }
        }
    }

    // note for a new highlight
    Popup {
        id: notePopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, root.width - 32)
        padding: 14
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        onOpened: noteField.forceActiveFocus()
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Note for this highlight"); font.bold: true }
            TextField {
                id: noteField
                Layout.fillWidth: true
                placeholderText: qsTr("Your note (optional)")
                onAccepted: saveNote.clicked()
                Accessible.name: qsTr("Note for the highlight")
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Cancel")
                    onClicked: notePopup.close()
                    Accessible.name: qsTr("Cancel, do not highlight")
                }
                Button {
                    id: saveNote
                    text: qsTr("Save")
                    highlighted: true
                    onClicked: { var t = noteField.text; notePopup.close(); root.saveHighlight(t) }
                    Accessible.name: qsTr("Save the highlight with this note")
                }
            }
        }
    }

    // a tap on an existing highlight: see and edit its note, or remove it
    Popup {
        id: hlPopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(420, root.width - 32)
        padding: 14
        modal: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        readonly property var entry: {
            var l = root.reader ? root.reader.highlights : []
            for (var i = 0; i < l.length; ++i) if (l[i].id === root.editingHighlight) return l[i]
            return null
        }
        onAboutToShow: hlNote.text = entry ? entry.note : ""
        ColumnLayout {
            anchors.fill: parent
            spacing: 10
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: hlPopup.entry ? hlPopup.entry.text : ""
                wrapMode: Text.Wrap
                maximumLineCount: 6
                elide: Text.ElideRight
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Highlighted text: %1").arg(text)
            }
            TextField {
                id: hlNote
                Layout.fillWidth: true
                placeholderText: qsTr("Note")
                onAccepted: saveHl.clicked()
                Accessible.name: qsTr("Note on this highlight")
            }
            RowLayout {
                Layout.fillWidth: true
                Button {
                    text: qsTr("Remove")
                    onClicked: { var id = root.editingHighlight; hlPopup.close(); root.removeAnnotation(id, true) }
                    Accessible.name: qsTr("Remove this highlight")
                }
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Close")
                    onClicked: hlPopup.close()
                    Accessible.name: qsTr("Close without saving the note")
                }
                Button {
                    id: saveHl
                    text: qsTr("Save note")
                    highlighted: true
                    onClicked: { root.reader.setHighlightNote(root.editingHighlight, hlNote.text); hlPopup.close() }
                    Accessible.name: qsTr("Save the note")
                }
            }
        }
    }

    Popup {
        id: displayPopup
        parent: Overlay.overlay
        x: Math.max(8, root.mapToItem(null, root.width - width - 8, 0).x)
        y: root.mapToItem(null, 0, 46).y
        width: 300
        padding: 14
        modal: false
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ColumnLayout {
            anchors.fill: parent
            spacing: 12
            RowLayout {
                spacing: 8
                Button {
                    text: qsTr("A−")
                    onClicked: root.reader.stepFont(-1)
                    Accessible.name: qsTr("Smaller text")
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    horizontalAlignment: Text.AlignHCenter
                    text: qsTr("%1 pt").arg(root.reader ? Math.round(root.reader.fontSize) : 0)
                    font.features: { "tnum": 1 }
                }
                Button {
                    text: qsTr("A+")
                    onClicked: root.reader.stepFont(1)
                    Accessible.name: qsTr("Larger text")
                }
            }
            RowLayout {
                spacing: 0
                ButtonGroup { id: famGroup }
                Button {
                    Layout.fillWidth: true; text: qsTr("Serif"); checkable: true; ButtonGroup.group: famGroup
                    checked: root.reader && root.reader.fontFamily === "serif"
                    onClicked: root.reader.fontFamily = "serif"
                }
                Button {
                    Layout.fillWidth: true; text: qsTr("Sans"); checkable: true; ButtonGroup.group: famGroup
                    checked: root.reader && root.reader.fontFamily === "sans"
                    onClicked: root.reader.fontFamily = "sans"
                }
            }
            RowLayout {
                spacing: 0
                ButtonGroup { id: themeGroup }
                Repeater {
                    model: [{ k: "auto", n: qsTr("Auto") }, { k: "light", n: qsTr("Light") }, { k: "sepia", n: qsTr("Sepia") }, { k: "dark", n: qsTr("Dark") }]
                    Button {
                        required property var modelData
                        Layout.fillWidth: true
                        text: modelData.n // plain-ok: integer
                        checkable: true
                        ButtonGroup.group: themeGroup
                        checked: root.reader && root.reader.theme === modelData.k
                        onClicked: root.reader.theme = modelData.k
                    }
                }
            }
            CheckBox {
                text: qsTr("Highlight the sentence being read")
                checked: root.reader && root.reader.highlight
                onToggled: root.reader.highlight = checked
                Accessible.name: qsTr("Highlight the sentence being read")
            }
            Label { textFormat: Text.PlainText; text: qsTr("Layout"); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
            RowLayout {
                spacing: 0
                ButtonGroup { id: modeGroup }
                Repeater {
                    model: [{ k: "paged", n: qsTr("Page"), d: qsTr("One page at a time") },
                            { k: "spread", n: qsTr("Two pages"), d: qsTr("Two pages side by side when the window is wide, else one page") },
                            { k: "scroll", n: qsTr("Scroll"), d: qsTr("The chapter as one scrolling column") }]
                    Button {
                        required property var modelData
                        objectName: "mode_" + modelData.k
                        Layout.fillWidth: true
                        text: modelData.n // plain-ok: integer
                        checkable: true
                        ButtonGroup.group: modeGroup
                        checked: root.reader && root.reader.layoutMode === modelData.k
                        onClicked: root.reader.layoutMode = modelData.k
                        Accessible.name: modelData.d
                    }
                }
            }
            CheckBox {
                objectName: "startRightBox"
                visible: root.reader !== null && root.reader.layoutMode === "spread" && root.reader.startChaptersOnRight !== undefined
                text: qsTr("Start chapters on a right page")
                checked: root.reader && root.reader.startChaptersOnRight === true
                onToggled: root.reader.startChaptersOnRight = checked
                Accessible.name: qsTr("Start chapters on a right page")
            }
            Label {
                textFormat: Text.PlainText
                visible: root.reader !== null && root.reader.layoutMode === "spread" && root.mode !== "spread"
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("The window is too narrow for two pages; showing one.")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            Label { textFormat: Text.PlainText; text: qsTr("Page turn"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; visible: root.mode !== "scroll" }
            Label {
                textFormat: Text.PlainText
                visible: root.mode !== "scroll" && Theme.reduceMotion
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                text: qsTr("Reduce motion is on in Settings, so pages turn without animation.")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
            RowLayout {
                spacing: 0
                visible: root.mode !== "scroll"
                ButtonGroup { id: animGroup }
                Repeater {
                    model: [{ k: "none", n: qsTr("None") }, { k: "slide", n: qsTr("Slide") }, { k: "fade", n: qsTr("Fade") }]
                    Button {
                        required property var modelData
                        objectName: "anim_" + modelData.k
                        Layout.fillWidth: true
                        text: modelData.n // plain-ok: integer
                        checkable: true
                        ButtonGroup.group: animGroup
                        checked: root.reader && root.reader.pageTurnAnimation === modelData.k
                        onClicked: root.reader.pageTurnAnimation = modelData.k
                        Accessible.name: qsTr("Page turn animation: %1").arg(modelData.n)
                    }
                }
            }
            Button {
                id: keysBtn
                Layout.fillWidth: true
                text: qsTr("Keyboard shortcuts")
                flat: true
                focusPolicy: Qt.TabFocus      // a click does not take the keys from the page (Space pages)
                onClicked: { displayPopup.close(); root.showShortcuts() }
                Accessible.name: qsTr("Show the keyboard shortcuts")
            }
        }
    }

    // the keys the reader answers to
    Popup {
        id: helpPopup
        parent: Overlay.overlay
        anchors.centerIn: Overlay.overlay
        width: Math.min(560, root.width - 32)
        height: Math.min(contentCol.implicitHeight + 28, root.height - 40)
        padding: 14
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
        ColumnLayout {
            id: contentCol
            anchors.fill: parent
            spacing: 8
            Accessible.role: Accessible.Pane
            Accessible.name: qsTr("Keyboard shortcuts")
            Label { textFormat: Text.PlainText; text: qsTr("Keyboard shortcuts"); font.bold: true; Accessible.role: Accessible.Heading }
            ListView {
                id: helpList
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: contentHeight
                clip: true
                spacing: 6
                model: root.shortcutList
                ScrollBar.vertical: ScrollBar {}
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Shortcut list")
                delegate: RowLayout {
                    id: hrow
                    required property var modelData
                    width: helpList.width
                    spacing: 12
                    Accessible.role: Accessible.StaticText
                    Accessible.name: qsTr("%1: %2").arg(modelData.keys).arg(modelData.what)
                    Label { textFormat: Text.PlainText; Layout.preferredWidth: 200; text: hrow.modelData.keys; font.bold: true; wrapMode: Text.Wrap; Accessible.ignored: true }
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: hrow.modelData.what; wrapMode: Text.Wrap; color: Theme.secondaryText; Accessible.ignored: true }
                }
            }
            RowLayout {
                Layout.fillWidth: true
                Item { Layout.fillWidth: true }
                Button {
                    text: qsTr("Close")
                    highlighted: true
                    onClicked: helpPopup.close()
                    Accessible.name: qsTr("Close the shortcut list")
                }
            }
        }
    }
}
