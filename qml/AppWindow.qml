// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "components"
import "views"
import "components/Fmt.js" as Fmt

// The whole application window. It talks to three objects only:
//   library : abp::LibraryModel   (roles in SPEC.md)
//   player  : abp::PlayerController
//   session : abp::Session
// qml/mock/ supplies stand-ins with the same names; the C++ types replace them.
ApplicationWindow {
    id: win
    property QtObject library
    property QtObject player
    property QtObject session
    property QtObject downloads            // contract request; null in builds that lack it
    property QtObject reader               // ebook reader (abp::ReaderController); null when absent
    property QtObject sync                 // SyncNow: library + progress sync on demand (docs/sync.md); null when absent
    property QtObject cross                // continue between listening and reading (CrossFormatService); null when absent
    property QtObject updater: null        // UpdateChecker (Settings > Updates, docs/updates.md); null when absent
    readonly property alias continuity: continuityObj
    readonly property alias undoNotice: undoBar         // the one-line notice with Undo (tests)
    readonly property alias prefs: prefsObj
    readonly property alias sidebar: sidebarBox      // for tests

    // navigation state (also driven by the render harness)
    property string page: "library"      // library continue authors series downloads settings nowplaying
    property string lastPage: "library"
    property string viewMode: "grid"     // grid | list
    property string searchText: ""
    // What the lists filter by: searchText after a short pause, so typing does not re-walk the whole library on every key.
    // Clearing the box applies at once. searchDelay 0 (tests) applies at once too.
    property string appliedQuery: ""
    property int searchDelay: 180
    onSearchTextChanged: { if (searchDelay <= 0 || searchText === "") { queryTimer.stop(); appliedQuery = searchText } else queryTimer.restart() }
    Timer { id: queryTimer; interval: win.searchDelay; onTriggered: win.appliedQuery = win.searchText }
    property string filterKind: ""       // "" | author | series
    property string filterValue: ""
    property bool drawerOpen: false
    // sort: 0 title, 1 author, 2 series, 3 added, 4 progress, 5 duration (LibraryModel.SortKey)
    property int sortKey: prefs.sortKey
    property bool sortDescending: prefs.sortDescending
    property var savedSort: null          // sort to restore after a series was opened in series order

    readonly property bool compact: width < 760
    // "Continue offline" from the splash: the cached library without a session, until the restore decides
    property bool offlineMode: false
    readonly property bool loggedIn: (session ? session.loggedIn : false) || offlineMode
    // The saved sign-in is still being read (keychain, gateway, first /api/me): neither the sign-in form nor the library yet.
    // Sessions without a `ready` property (mocks) are always ready. A read that does not return within restoreCeilingMs
    // (a stuck keychain or wallet prompt) gives up: restoreGaveUp shows the sign-in form with a message.
    readonly property bool sessionReady: session ? session.ready !== false : true
    property bool restoreGaveUp: false
    // "Sign in" was chosen on the splash: the core drops the restore (session.cancelRestore) and the form is usable; Continue offline stays
    // on offer until someone is signed in, although the restore no longer "gives up" (R3U-9)
    property bool signInChosen: false
    property int restoreCeilingMs: 10000
    readonly property bool restoring: !sessionReady && !restoreGaveUp && !offlineMode
    readonly property bool hasCachedCatalog: library !== null && library.count !== undefined && library.count > 0
    onSessionReadyChanged: if (sessionReady) { offlineMode = false; restoreGaveUp = false }
    // Signed out (expired session, Sign Out): the page and filters of the previous account are not there after the next sign-in (R3U-10)
    onLoggedInChanged: if (loggedIn) signInChosen = false; else { page = "library"; searchText = ""; filterKind = ""; filterValue = ""; drawerOpen = false }
    Timer {
        interval: win.restoreCeilingMs
        running: !win.sessionReady && !win.restoreGaveUp
        onTriggered: win.restoreGaveUp = true
    }
    readonly property alias splash: splashItem          // test hook
    readonly property bool browsing: page === "library" || page === "continue" || page === "authors" || page === "series"
    readonly property bool sortable: page === "library" || page === "continue"
    readonly property alias loginPage: loginView
    // features the backend may not have yet (docs/contract-requests.md); the UI hides what is missing
    readonly property bool hasBookmarks: player !== null && player.bookmarks !== undefined && player.addBookmark !== undefined
    readonly property bool canSort: library !== null && library.sortKey !== undefined
    readonly property bool hasLibraries: session !== null && session.libraries !== undefined
    property int bookCount: 0
    property int continueCount: 0

    readonly property var sortNames: [qsTr("Title"), qsTr("Author"), qsTr("Series"), qsTr("Date Added"), qsTr("Progress"), qsTr("Duration")]

    width: 1120
    height: 740
    minimumWidth: 480
    minimumHeight: 420
    visible: true
    title: restoring ? qsTr("Oriel") : !loggedIn ? qsTr("Sign In – Oriel")
         : (player && player.hasBook && player.playing ? Fmt.cleanTitle(player.title) + " – " : "") + qsTr("Oriel")

    Prefs { id: prefsObj }
    Binding { target: Theme; property: "reduceMotion"; value: prefsObj.reduceMotion }
    Binding { target: Theme; property: "tapToSeek"; value: prefsObj.tapToSeek }
    Binding { target: Theme; property: "showServerMarker"; value: prefsObj.showServerMarker }
    // after a big jump (a stray click on the progress bar), a notice with Undo
    SeekUndo { player: win.player; notify: function (text, action, cb) { undoBar.show(text, action, cb) } }

    // Listening and reading as one position: Listen / Read start from wherever the other format was used last (docs/sync.md)
    Continuity {
        id: continuityObj
        player: win.player; reader: win.reader; library: win.library; cross: win.cross
        notify: function (text, action, cb) { undoBar.show(text, action, cb) }
    }
    // "Mark as finished / not finished" for one book, a selection or a series, with the Undo notice (docs/sync.md)
    FinishedActions {
        id: finishedObj
        library: win.library
        notify: function (text, action, cb) { undoBar.show(text, action, cb) }
    }
    readonly property alias finishedActions: finishedObj
    function markFinished(id, finished, title) { finishedObj.mark(id, finished, title && title.length ? title : titleOf(id)) }
    // The series button asks first: marking a whole series is many changes at once.
    function markSeries(name, ids, finished) {
        seriesConfirm.seriesName = name; seriesConfirm.ids = ids; seriesConfirm.wanted = finished
        seriesConfirm.open()
    }
    readonly property alias seriesConfirmDialog: seriesConfirm   // tests
    Dialog {
        id: seriesConfirm
        objectName: "seriesConfirm"
        property string seriesName: ""
        property var ids: []
        property bool wanted: true
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: wanted ? qsTr("Mark series as finished?") : qsTr("Mark series as not finished?")
        standardButtons: Dialog.Cancel | Dialog.Ok
        onAccepted: finishedObj.markAll(ids, wanted, qsTr("“%1”").arg(seriesName))
        contentItem: Item {
            implicitWidth: 340
            implicitHeight: confirmText.implicitHeight
            Label {
                id: confirmText
                objectName: "seriesConfirmText"
                width: parent.width; wrapMode: Text.Wrap
                textFormat: Text.PlainText   // the series name comes from the server
                text: finishedObj.seriesConfirm(seriesConfirm.seriesName, seriesConfirm.ids, seriesConfirm.wanted)
            }
        }
    }
    Pane {
        id: undoBar
        objectName: "undoBar"
        property string text: ""
        property string action: ""
        property var callback: null
        function show(t, a, cb) { text = t; action = a; callback = cb; visible = true; hideTimer.restart() }
        function dismiss() { hideTimer.stop(); visible = false }
        parent: Overlay.overlay
        visible: false
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        y: parent ? parent.height - height - 72 : 0
        padding: 10
        z: 101
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
        Timer { id: hideTimer; interval: 9000; onTriggered: undoBar.visible = false }
        RowLayout {
            spacing: 12
            Label { textFormat: Text.PlainText; text: undoBar.text; wrapMode: Text.Wrap; Layout.maximumWidth: win.width - 160 }
            Button {
                objectName: "undoButton"
                visible: undoBar.action.length > 0
                text: undoBar.action // plain-ok: app-owned action label
                flat: true
                onClicked: { var cb = undoBar.callback; undoBar.dismiss(); if (cb) cb() }
            }
        }
    }

    // --- stats for sidebar badges (computed from model roles only) ---
    DelegateModel {
        id: stats
        model: win.library
        delegate: Item {}
        function recount() {
            var c = 0, n = items.count
            for (var i = 0; i < n; ++i) {
                var m = items.get(i).model
                if ((m.progress > 0 || m.ebookProgress > 0) && !m.isFinished) c++
            }
            win.bookCount = n
            win.continueCount = c
        }
        items.onChanged: recount()
        property Connections _src: Connections {
            target: stats.model instanceof QtObject ? stats.model : null
            ignoreUnknownSignals: true
            function onDataChanged() { Qt.callLater(stats.recount) }
        }
        Component.onCompleted: recount()
    }

    // ------------------------------------------------------------ actions
    function navigate(key) {
        if (key !== "nowplaying" && key !== "reader") lastPage = key
        page = key
        clearFilter()
        drawerOpen = false
    }
    function clearFilter() {
        filterKind = ""; filterValue = ""
        if (savedSort) { setSort(savedSort.key, savedSort.desc); savedSort = null }
    }
    function showFiltered(kind, value) {
        if (kind === "series" && !savedSort && sortKey !== 2) savedSort = { key: sortKey, desc: sortDescending }
        if (kind === "series") setSort(2, false)
        filterKind = kind; filterValue = value
        page = "library"; lastPage = "library"
        drawerOpen = false
    }
    function titleOf(id) {
        if (library && typeof library.titleOf === "function") return library.titleOf(id)
        var i = library && typeof library.indexOfBook === "function" ? library.indexOfBook(id) : -1
        return i >= 0 && typeof library.get === "function" ? library.get(i).title : ""
    }
    function toggleNowPlaying() {
        if (page === "nowplaying") page = lastPage
        else { lastPage = page; page = "nowplaying" }
    }
    // Plain reading: opens the ebook in the reader, never plays and never follows audio. `id` is the entry's id (or
    // an ebook item id); the ebook itself, its position and its downloads belong to the entry's ebookItemId.
    function readBook(id, format) {
        if (!reader) return
        var eid = library && typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(id) : id
        continuity.read(id, eid, format || (library && typeof library.ebookFormat === "function" && library.ebookFormat(id)) || "epub")
        if (page !== "reader") { if (page !== "nowplaying") lastPage = page; page = "reader" }
    }
    // Listen and follow along: plays the audio and shows the reader, which follows the narration.
    function readAlong(id) {
        openBook(id)
        if (page !== "reader") { if (page !== "nowplaying") lastPage = page; page = "reader" }
    }
    function openBook(id) {
        // an ebook without audio opens in the reader; nothing plays
        if (library && typeof library.isEbookOnly === "function" && library.isEbookOnly(id)) {
            readBook(id, library.ebookFormat(id))
            return
        }
        // (a book that is loaded and paused goes through here too: reading may have moved on since it was parked)
        continuity.listen(id, true, prefs.defaultRate)
    }
    function setSort(key, descending) {
        sortKey = key; sortDescending = descending
        prefs.sortKey = key; prefs.sortDescending = descending
        applySort()
    }
    function applySort() {
        if (!canSort) return
        library.sortKey = sortKey
        library.sortDescending = sortDescending
    }
    // header click in the list view: same column flips direction, a new one starts ascending
    function sortByColumn(key) { setSort(key, key === sortKey ? !sortDescending : false) }
    function stepRate(dir) { player.setRate(prefs.steppedRate(player.rate, dir)) }
    // Volume moves in 5% steps and lands on multiples of 5.
    function stepVolume(dir) { player.setVolume(Math.round((player.volume + dir * 0.05) * 20) / 20) }
    function skipBy(dir) { player.skip(dir * (dir < 0 ? prefs.skipBack : prefs.skipForward)) }
    function toggleSleep() {
        if (player.sleepRemainingSec > 0) player.cancelSleep()
        else if (prefs.sleepMinutes > 0) player.startSleep(prefs.sleepMinutes)
        else player.startSleepEndOfChapter()
    }
    function pageTitle() {
        if (filterKind === "author") return filterValue
        if (filterKind === "series") return filterValue
        switch (page) {
        case "library": return sidebarBox.libraryCount > 1 ? sidebarBox.currentLibraryName : qsTr("Library")
        case "continue": return qsTr("Continue Listening")
        case "authors": return qsTr("Authors")
        case "series": return qsTr("Series")
        case "downloads": return qsTr("Downloads")
        case "settings": return qsTr("Settings")
        case "nowplaying": return qsTr("Now Playing")
        case "reader": return qsTr("Reader")
        }
        return ""
    }
    // Opens a menu by name, for the render harness and tests ("sort", "libraries", "book", "volume").
    function closeMenus() { sortMenu.close(); sidebarBox.closeLibraryMenu(); libView.closeMenu(); transport.closeVolume() }
    function openMenu(which) {
        if (which === "sort") sortMenu.popup(sortBtn, 0, sortBtn.height + 2)
        else if (which === "libraries") sidebarBox.openLibraryMenu()
        else if (which === "volume") transport.openVolume()
        else if (which === "book") libView.openMenuForRow(2, 330, 260)
    }
    onLibraryChanged: applySort()
    onCanSortChanged: applySort()
    Component.onCompleted: applySort()

    // ---------------------------------------------------------- shortcuts
    // Plain keys are ignored while a text field has focus (it claims them first).
    // Space is also left alone when a button or combo box is focused, so it can press it.
    // The reader owns Space while it is reading a book aloud (ReaderListen.qml).
    // Space is play/pause on every page, including the reader. A plain ebook on the reader page owns the chapter keys (Ctrl+Left/Right, [ and ]).
    readonly property bool readerOwnsKeys: page === "reader" && reader !== null && reader.ebookOnly === true
    readonly property bool spaceFree: !(activeFocusItem && (activeFocusItem.checkable !== undefined || activeFocusItem.popup !== undefined || activeFocusItem.takesSpace === true))
                                      && !(reader && reader.tts && reader.tts.active)
    // Left / Right skip on the Now Playing page; elsewhere they move through the grid and lists.
    readonly property bool arrowsSkip: page === "nowplaying"
    readonly property bool live: loggedIn && player && player.hasBook
    Shortcut { sequences: ["Space"]; enabled: win.live && win.spaceFree; onActivated: continuityObj.togglePlay() }
    Shortcut { sequences: ["Left"]; enabled: win.live && win.arrowsSkip; onActivated: win.skipBy(-1) }
    Shortcut { sequences: ["Right"]; enabled: win.live && win.arrowsSkip; onActivated: win.skipBy(1) }
    Shortcut { sequences: ["Ctrl+Left"]; enabled: win.live && !win.readerOwnsKeys; onActivated: win.skipBy(-1) }
    Shortcut { sequences: ["Ctrl+Right"]; enabled: win.live && !win.readerOwnsKeys; onActivated: win.skipBy(1) }
    Shortcut { sequences: ["J"]; enabled: win.live; onActivated: win.skipBy(-1) }
    Shortcut { sequences: ["K"]; enabled: win.live; onActivated: win.skipBy(1) }
    Shortcut { sequences: ["["]; enabled: win.live && !win.readerOwnsKeys; onActivated: win.stepRate(-1) }
    Shortcut { sequences: ["]"]; enabled: win.live && !win.readerOwnsKeys; onActivated: win.stepRate(1) }
    Shortcut { sequences: ["M"]; enabled: win.loggedIn; onActivated: win.player.toggleMute() }
    Shortcut { sequences: ["Ctrl+Up"]; enabled: win.loggedIn; onActivated: win.stepVolume(1) }
    Shortcut { sequences: ["Ctrl+Down"]; enabled: win.loggedIn; onActivated: win.stepVolume(-1) }
    Shortcut { sequences: ["N", "Ctrl+]"]; enabled: win.live; onActivated: win.player.nextChapter() }
    Shortcut { sequences: ["P", "Ctrl+["]; enabled: win.live; onActivated: win.player.prevChapter() }
    // the reader page owns Ctrl+B (page bookmark); with both enabled the key did nothing there
    Shortcut { sequences: ["Ctrl+B"]; enabled: win.live && win.hasBookmarks && win.page !== "reader"; onActivated: win.player.addBookmark() }
    Shortcut { sequences: ["Ctrl+T"]; enabled: win.live; onActivated: win.toggleSleep() }
    Shortcut { sequences: ["Ctrl+N"]; enabled: win.loggedIn; onActivated: win.toggleNowPlaying() }
    Shortcut { sequences: ["Ctrl+F"]; enabled: win.loggedIn && win.browsing; onActivated: search.forceActiveFocus() }
    Shortcut { sequences: ["Ctrl+1"]; enabled: win.loggedIn; onActivated: win.navigate("library") }
    Shortcut { sequences: ["Ctrl+2"]; enabled: win.loggedIn; onActivated: win.navigate("continue") }
    Shortcut { sequences: ["Ctrl+3"]; enabled: win.loggedIn; onActivated: win.navigate("authors") }
    Shortcut { sequences: ["Ctrl+4"]; enabled: win.loggedIn; onActivated: win.navigate("series") }
    Shortcut { sequences: ["Ctrl+5"]; enabled: win.loggedIn; onActivated: win.navigate("downloads") }
    // Sync now: Ctrl+R (Cmd+R on macOS) and F5. Spelled out because StandardKey.Refresh is only F5 where the platform theme
    // has no binding of its own (plain X11/Wayland, offscreen); KDE, GNOME and macOS add Ctrl+R / Cmd+R. Off the Settings
    // page the result shows as a short notice.
    property bool syncAsked: false
    function runSync() {
        if (!win.loggedIn || win.sync === null || win.sync.busy) return
        win.syncAsked = true
        win.sync.syncNow()
    }
    Shortcut {
        sequences: ["Ctrl+R", "F5"]
        enabled: win.loggedIn && win.sync !== null && !win.sync.busy
        onActivated: win.runSync()
    }
    Connections {
        target: win.sync
        function onChanged() {
            if (!win.syncAsked || win.sync.state === "syncing") return
            win.syncAsked = false
            if (win.page === "settings") return
            undoBar.show(win.sync.state === "synced" ? qsTr("Synced just now") : qsTr("Sync failed: %1").arg(win.sync.error), "", null)
        }
    }
    Shortcut { sequences: ["Ctrl+,"]; enabled: win.loggedIn; onActivated: win.navigate("settings") }
    Shortcut { sequences: ["Ctrl+G"]; enabled: win.loggedIn && win.sortable; onActivated: win.viewMode = "grid" }
    Shortcut { sequences: ["Ctrl+Shift+L"]; enabled: win.loggedIn && win.sortable; onActivated: win.viewMode = "list" }
    Shortcut { sequences: ["Ctrl+Q"]; onActivated: Qt.quit() }

    // ------------------------------------------------------------ toolbar
    header: ToolBar {
        visible: win.loggedIn
        implicitHeight: 44
        Accessible.role: Accessible.ToolBar
        Accessible.name: qsTr("Toolbar")
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: win.compact ? 6 : 16
            anchors.rightMargin: 12
            spacing: 8

            GlyphButton {
                visible: win.compact
                glyph: "sidebar"
                tip: qsTr("Show sidebar")
                onClicked: win.drawerOpen = true
            }
            Label {
                textFormat: Text.PlainText
                text: win.pageTitle()
                font.pointSize: Theme.basePt * 1.2
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                Layout.maximumWidth: win.width * (win.compact ? 0.34 : 0.4)
            }
            Label {
                textFormat: Text.PlainText
                visible: !win.compact && win.browsing && shown >= 0
                readonly property int shown: view.shownCount
                text: Fmt.plural(shown, win.page === "authors" ? qsTr("author") : win.page === "series" ? qsTr("series") : qsTr("book"),
                                 win.page === "authors" ? qsTr("authors") : win.page === "series" ? qsTr("series") : qsTr("books"))
                color: Theme.secondaryText
            }
            ToolButton {
                visible: win.filterKind.length > 0
                text: win.compact ? qsTr("Clear") : qsTr("Clear Filter")
                onClicked: win.clearFilter()
                Accessible.name: qsTr("Clear filter and show all books")
            }
            Item { Layout.fillWidth: true; Layout.minimumWidth: 0 }

            // sort menu (library and continue pages)
            ToolButton {
                id: sortBtn
                visible: win.sortable && win.canSort
                flat: true
                implicitHeight: 36
                implicitWidth: sortRow.implicitWidth + 16
                focusPolicy: Qt.StrongFocus
                Accessible.name: qsTr("Sort by %1, %2").arg(win.sortNames[win.sortKey])
                                 .arg(win.sortDescending ? qsTr("descending") : qsTr("ascending"))
                ToolTip.visible: hovered; ToolTip.delay: 600; ToolTip.text: qsTr("Sort: %1").arg(win.sortNames[win.sortKey])
                onClicked: sortMenu.popup(0, height + 2)
                contentItem: Row {
                    id: sortRow
                    spacing: 6
                    Glyph { name: "sort"; width: 18; height: 18; color: sortBtn.palette.buttonText; anchors.verticalCenter: parent.verticalCenter }
                    Label {
                        textFormat: Text.PlainText
                        visible: !win.compact
                        text: win.sortNames[win.sortKey]
                        anchors.verticalCenter: parent.verticalCenter
                    }
                    Glyph {
                        name: win.sortDescending ? "down" : "up"; width: 12; height: 12; stroke: 2.2
                        color: Theme.secondaryText; anchors.verticalCenter: parent.verticalCenter
                    }
                }
                Menu {
                    id: sortMenu
                    ActionGroup { id: keyGroup }
                    ActionGroup { id: dirGroup }
                    Repeater {
                        model: win.sortNames
                        MenuItem {
                            required property int index
                            required property string modelData
                            action: Action {
                                text: modelData
                                checkable: true
                                checked: win.sortKey === index
                                ActionGroup.group: keyGroup
                                onTriggered: win.setSort(index, win.sortDescending)
                            }
                        }
                    }
                    MenuSeparator {}
                    MenuItem {
                        action: Action {
                            text: qsTr("Ascending")
                            checkable: true; checked: !win.sortDescending
                            ActionGroup.group: dirGroup
                            onTriggered: win.setSort(win.sortKey, false)
                        }
                    }
                    MenuItem {
                        action: Action {
                            text: qsTr("Descending")
                            checkable: true; checked: win.sortDescending
                            ActionGroup.group: dirGroup
                            onTriggered: win.setSort(win.sortKey, true)
                        }
                    }
                }
            }

            // grid / list switch, one checked at a time
            Row {
                visible: win.sortable
                spacing: 0
                ButtonGroup { id: viewGroup }
                GlyphButton {
                    glyph: "grid"; tip: qsTr("Show as grid (Ctrl+G)")
                    checkable: true; checked: win.viewMode === "grid"; ButtonGroup.group: viewGroup
                    onClicked: win.viewMode = "grid"
                }
                GlyphButton {
                    glyph: "list"; tip: qsTr("Show as list (Ctrl+Shift+L)")
                    checkable: true; checked: win.viewMode === "list"; ButtonGroup.group: viewGroup
                    onClicked: win.viewMode = "list"
                }
            }
            SearchField {
                id: search
                visible: win.browsing
                Layout.preferredWidth: win.compact ? 150 : 240
                Layout.minimumWidth: 90
                text: win.searchText
                onTextChanged: win.searchText = text
            }
            // The round arrow: the same pass as Ctrl+R (library, progress, queued uploads); a paused book here jumps to the
            // newest position (docs/sync.md). Spins while it runs; the result shows as the "Synced just now" notice.
            GlyphButton {
                id: syncBtn
                objectName: "toolbarSyncButton"
                visible: win.sync !== null
                glyph: "retry"
                tip: win.sync && win.sync.busy ? qsTr("Syncing with the server\u2026") : qsTr("Sync with the server (Ctrl+R)")
                enabled: win.sync !== null && !win.sync.busy
                onClicked: win.runSync()
                Accessible.description: qsTr("Pulls your latest progress from the server and refreshes the library")
                RotationAnimator {
                    target: syncBtn.contentItem
                    from: 0; to: 360; duration: 900
                    loops: Animation.Infinite
                    running: win.sync !== null && win.sync.busy && syncBtn.visible
                    onRunningChanged: if (!running) syncBtn.contentItem.rotation = 0
                }
            }
        }
    }

    // ------------------------------------------------------------ content
    LoginView {
        id: loginView
        anchors.fill: parent
        visible: !win.loggedIn && !win.restoring
        session: win.session
        restoreGaveUp: win.restoreGaveUp
    }

    // Neutral page while the saved sign-in is restored, so a returning user never sees the sign-in form flash up.
    RestoreSplash {
        id: splashItem
        anchors.fill: parent
        visible: win.restoring
        canContinueOffline: win.hasCachedCatalog
        onContinueOffline: win.offlineMode = true
        onSignIn: {
            win.signInChosen = true
            win.restoreGaveUp = true
            if (win.session && typeof win.session.cancelRestore === "function") win.session.cancelRestore()      // the core stops restoring: the form is usable
        }
    }
    // The restore gave up (stuck keychain or very slow server): say why the sign-in form is showing
    Label {
        objectName: "restoreGaveUpNote"
        visible: win.restoreGaveUp && !win.loggedIn
        anchors { top: parent.top; left: parent.left; right: parent.right; margins: 12 }
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        color: Theme.secondaryText
        text: qsTr("Couldn\u2019t read your saved sign-in yet. Sign in again, or wait: Oriel picks it up if it answers.")
    }
    // the splash is gone for good once it gave up: the cached library stays one click away
    Button {
        objectName: "gaveUpContinueOffline"
        visible: (win.restoreGaveUp || win.signInChosen) && !win.loggedIn && win.hasCachedCatalog
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 16 }
        flat: true
        text: qsTr("Continue offline")
        onClicked: win.offlineMode = true
    }

    component AppSidebar: Sidebar {
        current: (win.page === "nowplaying" || win.page === "reader") ? win.lastPage : win.page
        bookCount: win.bookCount
        continueCount: win.continueCount
        downloadCount: win.downloads ? win.downloads.count : -1
        libraries: win.hasLibraries ? win.session.libraries : null
        currentLibraryId: win.hasLibraries ? win.session.currentLibraryId : ""
        userLabel: win.session.username
        serverLabel: win.session.serverUrl.replace(/^https?:\/\//, "")
        onNavigate: key => win.navigate(key)
        onSelectLibrary: id => { win.session.selectLibrary(id); win.navigate("library") }
    }

    ColumnLayout {
        anchors.fill: parent
        visible: win.loggedIn
        spacing: 0

        RemoteAccessBanner {
            Layout.margins: 8
            session: win.session
            onOpenRequested: win.navigate("settings")
        }
        OfflineNotice {
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 8
            session: win.session; library: win.library
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            AppSidebar {
                id: sidebarBox
                visible: !win.compact
                Layout.fillHeight: true
                Layout.preferredWidth: 212
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: ({ library: 0, "continue": 0, authors: 1, series: 2, downloads: 3, settings: 4, nowplaying: 5, reader: 6 })[win.page]

                LibraryView {
                    id: libView
                    library: win.library
                    downloads: win.downloads
                    playingId: win.player.bookId ? String(win.player.bookId) : ""
                    mode: win.viewMode
                    query: win.appliedQuery
                    kind: win.filterKind.length ? win.filterKind : (win.page === "continue" ? "continue" : "all")
                    kindValue: win.filterValue
                    sortKey: win.canSort ? win.sortKey : -1
                    sortDescending: win.sortDescending
                    onOpenBook: id => win.openBook(id)
                    onReadBook: id => win.readBook(id)
                    onReadAlong: id => win.readAlong(id)
                    onShowFiltered: (kind, value) => win.showFiltered(kind, value)
                    onMarkFinished: (id, finished) => win.markFinished(id, finished, win.titleOf(id))
                    onMarkSeries: (name, ids, finished) => win.markSeries(name, ids, finished)
                    onSortBy: key => win.sortByColumn(key)
                }
                GroupView {
                    id: authorsView
                    library: win.library
                    kind: "author"
                    query: win.appliedQuery
                    onPicked: name => win.showFiltered("author", name)
                }
                GroupView {
                    id: seriesView
                    library: win.library
                    kind: "series"
                    query: win.appliedQuery
                    onPicked: name => win.showFiltered("series", name)
                }
                DownloadsView {
                    id: downloadsView
                    downloads: win.downloads
                    playingId: win.player.bookId ? String(win.player.bookId) : ""
                    onOpenBook: id => win.openBook(id)
                    onReadBook: id => win.readBook(id, "epub")
                    onBrowse: win.navigate("library")
                }
                SettingsView { session: win.session; player: win.player; prefs: win.prefs; downloads: win.downloads; reader: win.reader; cross: win.cross; sync: win.sync; updater: win.updater }
                NowPlayingView {
                    player: win.player; downloads: win.downloads; reader: win.reader; library: win.library
                    onReadRequested: win.page = "reader"
                    onEbookReadRequested: id => win.readBook(id)
                    onMarkFinishedRequested: (id, finished, title) => win.markFinished(id, finished, title)
                    notify: function (t, a, cb) { undoBar.show(t, a, cb) }
                }
                ReaderView { id: readerView; reader: win.reader; library: win.library; notify: function (t, a, cb) { undoBar.show(t, a, cb) }
                    onMarkFinishedRequested: (id, finished, title) => win.markFinished(id, finished, title)
                    onCloseRequested: win.page = (win.reader && win.reader.ebookOnly) ? win.lastPage : "nowplaying" }
            }
        }

        // loading, buffering and a failed load (R3U-1)
        PlaybackStatus {
            id: playStatus
            Layout.fillWidth: true
            Layout.leftMargin: 8; Layout.rightMargin: 8; Layout.bottomMargin: 8
            player: win.player
            canRetry: continuityObj.lastLoadId.length > 0
            onRetryRequested: { dismissed = true; continuityObj.listen(continuityObj.lastLoadId, true, win.prefs.defaultRate) }
        }

        TransportBar {
            id: transport
            Layout.fillWidth: true
            visible: win.player.hasBook
            player: win.player
            continuity: continuityObj
            skipBack: prefs.skipBack
            skipForward: prefs.skipForward
            sleepDefault: prefs.sleepMinutes
            rates: prefs.rates
            reader: win.reader
            onOpenNowPlaying: win.toggleNowPlaying()
            onReadRequested: win.page = "reader"
        }
    }

    // the reader page needs a book with an ebook: leave it when that stops being true
    Connections {
        target: win.reader
        ignoreUnknownSignals: true
        function onAvailableChanged() { if (win.reader && !win.reader.available && !win.reader.ebookOnly && win.page === "reader") win.page = "nowplaying" }
        // the reader was reset under us (another book started): leave the empty page
        function onOpenChanged() { if (win.reader && !win.reader.isOpen && !win.reader.ebookOnly && win.page === "reader" && !win.reader.available) win.page = "nowplaying" }
    }

    // view currently feeding the toolbar count
    property var view: page === "authors" ? authorsView : page === "series" ? seriesView : libView

    onDrawerOpenChanged: if (drawerOpen && compact) drawer.open(); else drawer.close()

    // The once-per-launch update check (docs/updates.md): a few seconds after start, never before the window is up. It is a no-op
    // when the switch is off, within six hours of the last check, or for a copy that must not update itself.
    Timer {
        interval: 5000
        running: win.updater !== null && win.prefs.checkUpdates
        onTriggered: win.updater.checkOnStart(win.prefs.checkUpdates)
    }
    Connections {
        target: win.updater
        ignoreUnknownSignals: true
        function onUpdateFound(version) {
            undoBar.show(qsTr("Oriel %1 is available.").arg(version), qsTr("Settings"), function () { win.navigate("settings") })
        }
    }

    // "Position updated from <device>" (docs/sync.md): one line, a few seconds
    Pane {
        id: noticeBar
        parent: Overlay.overlay
        visible: !!win.player && win.player.notice !== undefined && win.player.notice.length > 0
        anchors.horizontalCenter: parent ? parent.horizontalCenter : undefined
        y: parent ? parent.height - height - 72 - (undoBar.visible ? undoBar.height + 8 : 0) : 0     // above the Undo notice, not on it
        padding: 10
        z: 100
        Label { textFormat: Text.PlainText; text: win.player && win.player.notice ? win.player.notice : ""; wrapMode: Text.Wrap; width: Math.min(implicitWidth, win.width - 80) }
    }

    Drawer {
        id: drawer
        edge: Qt.LeftEdge
        width: 232
        height: win.height
        modal: true
        interactive: win.compact
        onClosed: win.drawerOpen = false
        AppSidebar { anchors.fill: parent }
    }
}
