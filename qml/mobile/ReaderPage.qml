// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"

// The phone and tablet reader (android-design.md section 9): a full-screen page above the tabs and the MiniPlayer, opened
// by MobileWindow.openReader(followAudio). All logic is in `reader` (abp::ReaderController, or the mock). This file is the
// page (ReaderStage, shared with the desktop), the chrome that comes and goes, and the sheets.
//
//   * The page never resizes when the chrome shows or hides: re-paginating on every tap would lose the reader's place and
//     cost a layout. The chrome is drawn over the page; a thin line at the bottom (chapter, page, or the gap note) stays.
//   * Taps: left third back, right third forward, centre toggles the chrome (ReaderStage, touch mode). A swipe turns the page.
//     Long press selects a word; keep the finger down and drag to grow it; the bar offers Sentence, Copy, Highlight, Note.
//   * Read Along (the book has audio and follows it): a transport bar of play/pause and skips talks to `player`, which is the
//     remote proxy when the core runs in the service. Listen (a plain ebook) is a sheet and keeps the screen on while it speaks.
Item {
    id: root
    property QtObject reader
    property QtObject player
    property QtObject platform
    property QtObject prefs
    property var win: null
    property bool followAudio: false            // opened from Now Playing's Read Along
    property int autoHideMs: 4000               // chrome hides itself after this long without a touch (0: never)

    readonly property bool ready: reader !== null && reader.isOpen
    readonly property bool ebookOnly: reader !== null && reader.ebookOnly === true
    readonly property bool readAlong: ready && !ebookOnly
    readonly property bool tablet: Theme.sizeClass !== "compact"
    readonly property color fg: reader ? reader.textColor : Theme.text
    readonly property color bg: reader ? reader.pageColor : Theme.base
    readonly property color chromeBg: Qt.tint(bg, Qt.alpha(fg, 0.07))
    readonly property color chromeFg: fg
    property bool chromeShown: true
    property bool searchOpen: false
    property int sheetCount: 0
    readonly property var marginDp: { var m = prefs ? prefs.readerMargin : "normal"; var base = m === "narrow" ? 12 : m === "wide" ? 36 : 20; return tablet ? base * 2.4 : base }
    readonly property alias stage: stage
    readonly property alias topBar: topBar
    readonly property alias bottomBar: bottomBar
    readonly property alias transport: transport
    readonly property alias selectionBar: selBar
    readonly property bool speaking: reader !== null && reader.tts !== null && reader.tts !== undefined && reader.tts.speaking === true
    readonly property bool followingAudio: readAlong && reader.following === true && player !== null && player.playing === true
    // the screen stays on only while the app itself is "reading to" the user: audio following, or text-to-speech
    readonly property bool wantScreenOn: prefs !== null && prefs.readerKeepScreenOn && (followingAudio || speaking)
    objectName: "readerPage"
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Reader")

    // Back, as MobileWindow.handleBack asks: a selection, then search, then the chrome's own sheets are the window's job
    function handleBack() {
        if (!reader) return false
        if (reader.hasSelection) { reader.clearSelection(); return true }
        if (searchOpen) { closeSearch(); return true }
        if (reader.canGoBack) { reader.goBack(); return true }
        return false
    }
    function close() { if (win && typeof win.closeReader === "function") win.closeReader() }
    function showChrome() { chromeShown = true; hideTimer.restart() }
    function toggleChrome() { chromeShown = !chromeShown; if (chromeShown) hideTimer.restart(); else hideTimer.stop() }
    // Sheets are created from this page's components, so they cannot outlive it: the window asks for them to be dropped
    // (closed at once, without the slide) before it removes the page.
    property var liveSheets: []
    function dropSheets() {
        var l = liveSheets.slice()
        liveSheets = []
        for (var i = 0; i < l.length; ++i) { l[i].shown = false; l[i].visible = false; l[i].closed() }
    }
    function openSub(comp, props) {
        if (!win || typeof win.openSheet !== "function") return null
        var s = win.openSheet(comp, props)
        if (!s) return null
        sheetCount++
        liveSheets = liveSheets.concat([s])
        hideTimer.stop()
        s.closed.connect(function () {
            liveSheets = liveSheets.filter(function (x) { return x !== s })
            sheetCount = Math.max(0, sheetCount - 1)
            if (sheetCount === 0 && chromeShown) hideTimer.restart()
        })
        return s
    }
    function openContents(tab) { return openSub(contentsC, { reader: reader, tab: tab === undefined ? 0 : tab,
                                     notify: win && typeof win.showSnackbar === "function" ? function (t, a, cb) { win.showSnackbar(t, a, cb) } : null }) }
    function openSettings() { return openSub(settingsC, { reader: reader, prefs: prefs }) }
    // "..." in the top bar: Mark as finished / not finished for the open book
    readonly property string ebookItem: ready && typeof reader.currentEbookId === "function" ? reader.currentEbookId() : ""
    readonly property bool canMark: !!win && !!win.library && typeof win.library.markFinished === "function" && ebookItem.length > 0
    function openMore() { return openSub(moreC, { win: win, ebookItem: ebookItem }) }
    function openListen() { return openSub(listenC, { reader: reader }) }
    function openSearch() { searchOpen = true; showChrome(); searchField.forceActiveFocus() }
    function closeSearch() {
        searchOpen = false
        searchTimer.stop()
        if (reader) reader.clearSearch()
        searchField.text = ""
    }
    function runSearch(q) {                     // q: tests and renders type the text for you
        if (q !== undefined) { searchOpen = true; searchField.text = q }
        searchTimer.stop()
        if (!reader) return
        reader.search(searchField.text)
        if (searchField.text.trim().length >= 2) openSub(resultsC, { reader: reader })
    }
    function addNote() {
        if (!reader || !reader.hasSelection) return
        var s = openSub(noteC, { quote: reader.selectedText })
        if (s) s.saved.connect(function (t) { reader.addHighlight(t) })
    }

    Component.onCompleted: {
        if (!reader) return
        reader.openReader()
        if (followAudio && !ebookOnly && reader.following === false) reader.jumpToAudio()
        showChrome()
    }
    Component.onDestruction: {
        if (platform && typeof platform.setKeepScreenOn === "function") platform.setKeepScreenOn(false)
        if (reader) reader.closeReader()
    }
    onWantScreenOnChanged: if (platform && typeof platform.setKeepScreenOn === "function") platform.setKeepScreenOn(wantScreenOn)
    // when the book opens after the page (the download is still running), a Read Along open jumps to the audio then
    onReadyChanged: if (ready && followAudio && !ebookOnly && reader.following === false) reader.jumpToAudio()
    Binding { target: root.reader; property: "systemDark"; value: Theme.isDark; when: root.reader !== null }

    Timer { id: hideTimer; interval: root.autoHideMs; running: false; repeat: false
        onTriggered: if (root.autoHideMs > 0 && root.sheetCount === 0 && !root.searchOpen && !selBar.visible) root.chromeShown = false }
    Timer { id: searchTimer; interval: 280; onTriggered: root.runSearch() }

    Connections {
        target: root.reader
        ignoreUnknownSignals: true
        function onExternalLinkRequested(url) {
            var s = root.openSub(confirmC, { title: qsTr("Open this link in your web browser?"), message: url, confirmText: qsTr("Open") })
            if (s) s.confirmed.connect(function () { root.reader.openExternal(url) })
        }
        function onFootnoteRequested(text) {
            var s = root.openSub(footnoteC, { text: text })
            if (s) s.goToNote.connect(function () { root.reader.jumpToFootnote() })
        }
        function onHighlightActivated(id) {
            var h = null, list = root.reader.highlights
            for (var i = 0; i < list.length; ++i) if (list[i].id === id) h = list[i]
            var s = root.openSub(noteC, { quote: h ? h.text : "", note: h ? h.note : "", removable: true })
            if (s) {
                s.saved.connect(function (t) { root.reader.setHighlightNote(id, t) })
                s.removed.connect(function () { root.reader.removeHighlight(id) })
            }
        }
    }

    // ------------------------------------------------------------------ the page
    Rectangle { anchors.fill: parent; color: root.bg }

    Item {
        id: area
        anchors.fill: parent
        anchors.leftMargin: Theme.safeLeft; anchors.rightMargin: Theme.safeRight

        ReaderStage {
            id: stage
            reader: root.reader
            touch: true
            speakPage: true
            tapAnywhereForward: root.prefs !== null && root.prefs.readerTapForward
            zoneX: x
            zoneW: area.width
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            anchors.topMargin: Theme.safeTop + 16
            anchors.bottomMargin: Theme.safeBottom + 30
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.max(160, Math.min(parent.width - 2 * root.marginDp, 640))
            onCentreTapped: root.toggleChrome()
        }
        // taps beside a tablet's text column count too; the stage takes the ones on the column
        TapHandler {
            enabled: root.ready
            acceptedDevices: PointerDevice.AllDevices
            onTapped: point => {
                var x = point.position.x
                if (x >= stage.x && x <= stage.x + stage.width) return
                if (root.reader.hasSelection) { root.reader.clearSelection(); return }
                stage.zoneTap(x)
            }
        }

        // Screen readers: the toolbar hides itself after a few seconds and a swipe cannot turn the page, so these three
        // invisible buttons stay in the accessibility tree (no touch handling, so they never catch a tap) (R3U-19d).
        Column {
            objectName: "readerA11yActions"
            x: 0; y: parent.height - height - Theme.safeBottom
            width: 48
            opacity: 0
            visible: root.ready
            Item { objectName: "a11yShowBar"; width: 48; height: 16; Accessible.role: Accessible.Button; Accessible.name: qsTr("Show the reading toolbar"); Accessible.onPressAction: root.showChrome() }
            Item { objectName: "a11yPrevPage"; width: 48; height: 16; Accessible.role: Accessible.Button; Accessible.name: qsTr("Previous page"); Accessible.onPressAction: root.reader.prevPage() }
            Item { objectName: "a11yNextPage"; width: 48; height: 16; Accessible.role: Accessible.Button; Accessible.name: qsTr("Next page"); Accessible.onPressAction: root.reader.nextPage() }
        }

        // the line that stays when the chrome is gone: the gap note while the audio is where the text has no words, else place
        Label {
            textFormat: Text.PlainText
            id: footer
            objectName: "footerLine"
            anchors.left: stage.left; anchors.right: stage.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: Theme.safeBottom + 6
            height: 20
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            font.pointSize: Theme.smallPt * 0.9
            font.italic: stage.gapShown
            color: Qt.alpha(root.fg, 0.62)
            text: !root.ready ? "" : stage.gapShown ? qsTr("Audio not in text here — holding your place")
                : root.reader.frontMatter === true ? qsTr("%1 · Front matter · Page %2 of %3").arg(root.reader.chapterTitle).arg(root.reader.page + 1).arg(root.reader.pageCount)
                : qsTr("%1 · Page %2 of %3").arg(root.reader.chapterTitle).arg(root.reader.page + 1).arg(root.reader.pageCount)
            Accessible.ignored: !stage.gapShown
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("Audio not in text here, holding your place")
        }

        // a chapter is being built in the background (R3S-6): the page is covered by the placeholder until it is ready
        Rectangle {
            objectName: "chapterLoadingCover"
            anchors.fill: stage
            visible: root.ready && root.reader.chapterLoading === true
            color: root.bg
        }
        // opening, errors, loading a chapter
        Column {
            anchors.centerIn: parent
            spacing: 10
            visible: !root.ready || root.reader.chapterLoading === true
            BusyIndicator { anchors.horizontalCenter: parent.horizontalCenter; running: root.reader !== null && (root.reader.busy || root.reader.chapterLoading === true); visible: running }
            Label {
                textFormat: Text.PlainText
                width: Math.min(360, area.width - 40)
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.ready ? qsTr("Loading chapter…") : root.reader && root.reader.status.length ? root.reader.status : qsTr("Opening the book…")
                color: root.fg
                Accessible.role: Accessible.StaticText
                Accessible.name: text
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

        // ------------------------------------------------------------------ selection actions
        Row {
            id: selBar
            objectName: "selectionBar"
            visible: root.ready && root.reader.hasSelection && !stage.selectionDragging
            spacing: 4
            readonly property rect sr: root.reader ? root.reader.selectionRect : Qt.rect(0, 0, 0, 0)
            readonly property real selTop: sr.y + stage.y
            readonly property real selBottom: sr.y + sr.height + stage.y
            x: Math.max(4, Math.min(area.width - width - 4, stage.x + sr.x))
            y: selTop - height - 10 < Theme.safeTop + 4 ? selBottom + 18 : selTop - height - 10
            z: 5
            component SelButton: Button {
                implicitHeight: Theme.touchMin
                implicitWidth: Math.max(Theme.touchMin, implicitContentWidth + 24)
                font.pointSize: Theme.smallPt
                palette.button: Qt.tint(root.bg, Qt.alpha(root.fg, 0.14))
                palette.buttonText: root.fg
            }
            SelButton { objectName: "selCopy"; text: qsTr("Copy"); onClicked: { root.reader.copySelection(); root.reader.clearSelection() } Accessible.name: qsTr("Copy the selected text") }
            SelButton { objectName: "selSentence"; text: qsTr("Sentence"); onClicked: root.reader.selectSentenceAt(selBar.sr.x + selBar.sr.width / 2, selBar.sr.y + selBar.sr.height / 2); Accessible.name: qsTr("Select the whole sentence") }
            SelButton { objectName: "selHighlight"; text: qsTr("Highlight"); enabled: root.reader && root.reader.canAnnotate; onClicked: root.reader.addHighlight(""); Accessible.name: qsTr("Highlight the selected text") }
            SelButton { objectName: "selNote"; text: qsTr("Note"); enabled: root.reader && root.reader.canAnnotate; onClicked: root.addNote(); Accessible.name: qsTr("Highlight the selected text and add a note") }
        }

        // ------------------------------------------------------------------ top chrome
        Rectangle {
            id: topBar
            objectName: "topBar"
            width: parent.width
            height: Theme.topBarHeight + Theme.safeTop
            color: root.chromeBg
            opacity: root.chromeShown ? 1 : 0
            visible: opacity > 0
            y: root.chromeShown ? 0 : -height
            Behavior on opacity { NumberAnimation { duration: Theme.ms(140) } }
            Behavior on y { NumberAnimation { duration: Theme.ms(140); easing.type: Easing.OutCubic } }
            Accessible.role: Accessible.ToolBar
            Accessible.name: qsTr("Reader toolbar")
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Qt.alpha(root.fg, 0.16) }
            RowLayout {
                anchors.fill: parent
                anchors.topMargin: Theme.safeTop
                anchors.leftMargin: 4; anchors.rightMargin: 4
                spacing: 0
                visible: !root.searchOpen
                IconButton { objectName: "backBtn"; glyph: "arrow-left"; tip: qsTr("Close the reader"); color: root.chromeFg; onClicked: root.close() }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: root.reader ? root.reader.bookTitle : ""; color: root.chromeFg; font.weight: Font.DemiBold; elide: Text.ElideRight; Accessible.ignored: true }
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: root.reader ? root.reader.chapterTitle : ""; color: Qt.alpha(root.chromeFg, 0.7); font.pointSize: Theme.smallPt; elide: Text.ElideRight; Accessible.ignored: true }
                }
                IconButton { objectName: "searchBtn"; glyph: "search"; tip: qsTr("Search in the book"); color: root.chromeFg; enabled: root.ready; onClicked: root.openSearch() }
                IconButton {
                    objectName: "bookmarkBtn"
                    glyph: "bookmark"
                    tip: root.reader && root.reader.pageBookmarked ? qsTr("Remove bookmark from this page") : qsTr("Bookmark this page")
                    color: root.reader && root.reader.pageBookmarked ? Theme.highlight : root.chromeFg
                    enabled: root.ready && root.reader.canAnnotate
                    onClicked: root.reader.toggleBookmark()
                }
                AbstractButton {
                    objectName: "aaBtn"
                    implicitWidth: Theme.touchMin; implicitHeight: Theme.touchMin
                    Accessible.name: qsTr("Reading settings")
                    Accessible.role: Accessible.Button
                    onClicked: root.openSettings()
                    contentItem: Label { textFormat: Text.PlainText; text: "Aa"; color: root.chromeFg; font.weight: Font.DemiBold; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; Accessible.ignored: true }
                    background: Rectangle { radius: width / 2; color: parent.down ? Qt.alpha(root.fg, 0.14) : "transparent" }
                }
                IconButton { objectName: "moreBtn"; glyph: "more"; tip: qsTr("More actions for this book"); color: root.chromeFg; visible: root.canMark; onClicked: root.openMore() }
            }
            // search mode replaces the bar
            RowLayout {
                anchors.fill: parent
                anchors.topMargin: Theme.safeTop
                anchors.leftMargin: 4; anchors.rightMargin: 4
                spacing: 0
                visible: root.searchOpen
                IconButton { objectName: "searchClose"; glyph: "close"; tip: qsTr("Close search"); color: root.chromeFg; onClicked: root.closeSearch() }
                TextField {
                    id: searchField
                    objectName: "searchField"
                    Layout.fillWidth: true
                    placeholderText: qsTr("Search in the book")
                    color: root.chromeFg
                    placeholderTextColor: Qt.alpha(root.chromeFg, 0.6)
                    inputMethodHints: Qt.ImhNoPredictiveText
                    background: Item {}
                    onTextChanged: if (root.searchOpen) searchTimer.restart()
                    onAccepted: root.runSearch()
                    Accessible.name: qsTr("Search in the book")
                    Accessible.role: Accessible.EditableText
                }
                Label {
                    textFormat: Text.PlainText
                    visible: root.reader !== null && root.reader.searchCount > 0
                    text: root.reader && root.reader.searchCurrent >= 0 ? qsTr("%1 of %2").arg(root.reader.searchCurrent + 1).arg(root.reader.searchCount) : String(root.reader ? root.reader.searchCount : 0)
                    color: Qt.alpha(root.chromeFg, 0.7); font.pointSize: Theme.smallPt
                    font.features: { "tnum": 1 }
                }
                IconButton { objectName: "matchPrev"; glyph: "up"; tip: qsTr("Previous match"); color: root.chromeFg; enabled: root.reader !== null && root.reader.searchCount > 0; onClicked: root.reader.prevMatch() }
                IconButton { objectName: "matchNext"; glyph: "down"; tip: qsTr("Next match"); color: root.chromeFg; enabled: root.reader !== null && root.reader.searchCount > 0; onClicked: root.reader.nextMatch() }
            }
        }

        // ------------------------------------------------------------------ bottom chrome
        Column {
            id: bottomBar
            objectName: "bottomBar"
            width: parent.width
            opacity: root.chromeShown ? 1 : 0
            visible: opacity > 0
            y: root.chromeShown ? parent.height - height : parent.height
            Behavior on opacity { NumberAnimation { duration: Theme.ms(140) } }
            Behavior on y { NumberAnimation { duration: Theme.ms(140); easing.type: Easing.OutCubic } }

            // Read Along: the audio, from the page. Skips and play/pause go to the player (over IPC when it is the proxy).
            Rectangle {
                id: transport
                objectName: "transport"
                width: parent.width
                height: visible ? 64 : 0
                visible: root.readAlong && root.player !== null
                color: root.chromeBg
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Qt.alpha(root.fg, 0.16) }
                Accessible.role: Accessible.Pane
                Accessible.name: qsTr("Read Along controls")
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: 8; anchors.rightMargin: 8
                    spacing: 0
                    AbstractButton {
                        objectName: "jumpBtn"
                        visible: root.reader !== null && root.reader.following === false
                        Layout.preferredHeight: Theme.touchMin
                        padding: 12
                        text: qsTr("Jump to audio")
                        Accessible.name: qsTr("Jump to the page the audiobook is on")
                        onClicked: { root.reader.jumpToAudio(); root.showChrome() }
                        contentItem: Label { textFormat: Text.PlainText; text: parent.text; color: Theme.highlightedText; font.pointSize: Theme.smallPt; verticalAlignment: Text.AlignVCenter; Accessible.ignored: true }
                        background: Rectangle { radius: height / 2; color: Theme.highlight }
                    }
                    Item { Layout.fillWidth: true }
                    IconButton { objectName: "skipBack"; glyph: "back"; badge: String(root.prefs ? root.prefs.skipBack : 15); tip: qsTr("Skip back %1 seconds").arg(root.prefs ? root.prefs.skipBack : 15); color: root.chromeFg; onClicked: { root.player.skip(-(root.prefs ? root.prefs.skipBack : 15)); root.showChrome() } }
                    IconButton {
                        objectName: "playPause"
                        glyph: root.player && root.player.playing ? "pause" : "play"
                        glyphSize: 32
                        implicitWidth: 56; implicitHeight: 56
                        tip: root.player && root.player.playing ? qsTr("Pause") : qsTr("Play")
                        color: root.chromeFg
                        onClicked: { if (root.win && root.win.continuity) root.win.continuity.togglePlay(); else root.player.togglePlay(); root.showChrome() }
                    }
                    IconButton { objectName: "skipFwd"; glyph: "fwd"; badge: String(root.prefs ? root.prefs.skipForward : 30); tip: qsTr("Skip forward %1 seconds").arg(root.prefs ? root.prefs.skipForward : 30); color: root.chromeFg; onClicked: { root.player.skip(root.prefs ? root.prefs.skipForward : 30); root.showChrome() } }
                    Item { Layout.fillWidth: true }
                    AbstractButton {
                        objectName: "playHere"
                        visible: root.reader !== null && root.reader.canPlayFromHere
                        Layout.preferredHeight: Theme.touchMin
                        padding: 12
                        text: qsTr("Play from here")
                        Accessible.name: qsTr("Play the audiobook from the top of this page")
                        onClicked: { root.reader.playFromHere(); if (root.player && !root.player.playing) root.player.play(); root.showChrome() }
                        contentItem: Label { textFormat: Text.PlainText; text: parent.text; color: root.chromeFg; font.pointSize: Theme.smallPt; verticalAlignment: Text.AlignVCenter; Accessible.ignored: true }
                        background: Rectangle { radius: height / 2; color: "transparent"; border.width: 1; border.color: Qt.alpha(root.fg, 0.3) }
                    }
                }
            }
            // contents, where you are, Listen
            Rectangle {
                id: statusRow
                width: parent.width
                height: Theme.topBarHeight + Theme.safeBottom
                color: root.chromeBg
                Rectangle { anchors.top: parent.top; width: parent.width; height: 1; color: Qt.alpha(root.fg, 0.16); visible: !transport.visible }
                RowLayout {
                    anchors.fill: parent
                    anchors.bottomMargin: Theme.safeBottom
                    anchors.leftMargin: 4; anchors.rightMargin: 4
                    spacing: 0
                    IconButton { objectName: "contentsBtn"; glyph: "list"; tip: qsTr("Contents, bookmarks and highlights"); color: root.chromeFg; enabled: root.ready; onClicked: root.openContents(0) }
                    Label {
                        textFormat: Text.PlainText
                        objectName: "placeText"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        font.pointSize: Theme.smallPt
                        font.features: { "tnum": 1 }
                        color: Qt.alpha(root.chromeFg, 0.8)
                        text: !root.ready ? "" : qsTr("Page %1 of %2 · %3%").arg(root.reader.page + 1).arg(root.reader.pageCount).arg(Math.round(root.reader.readProgress * 100))
                        Accessible.role: Accessible.StaticText
                    }
                    IconButton {
                        objectName: "listenBtn"
                        visible: root.ebookOnly && root.reader.tts !== null && root.reader.tts !== undefined && root.reader.tts.available === true
                        glyph: "headphones"
                        tip: root.speaking ? qsTr("Listen: speaking, open the controls") : qsTr("Listen: read this book aloud")
                        color: root.speaking ? Theme.highlight : root.chromeFg
                        enabled: root.ready
                        onClicked: root.openListen()
                    }
                }
            }
        }
    }

    Component { id: contentsC; ReaderContentsSheet {} }
    Component { id: settingsC; ReaderSettingsSheet {} }
    Component { id: resultsC; ReaderResultsSheet {} }
    Component { id: listenC; ReaderListenSheet {} }
    Component { id: noteC; ReaderNoteSheet {} }
    Component { id: footnoteC; ReaderFootnoteSheet {} }
    Component { id: confirmC; ConfirmSheet {} }
    Component { id: moreC; ReaderMoreSheet {} }
}
