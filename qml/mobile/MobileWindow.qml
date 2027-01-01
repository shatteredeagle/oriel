// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "onboarding"

// The phone and tablet shell (android-design.md section 3). Same five data properties as AppWindow, so the data seam in
// docs/design.md holds: library (LibraryModel), player, session, downloads, reader (null when absent).
//
// SHARED CONTRACT for the other A4 pages (M2 library/title page, M3 now playing and sheets):
//   win.openBook(bookId)            push mobile/BookPage on the current tab's StackView
//   win.openNowPlaying()            the full-screen Now Playing sheet (mobile/NowPlayingSheet)
//   win.openSheet(component, props) instantiate `component` (its root is a BottomSheet) in the sheet host and open it;
//                                   back and the scrim close it; returns the instance
//   win.showSnackbar(text, actionText, actionCallback)
//   win.openGroup(kind, name)       kind "series" | "author": push mobile/LibraryPage filtered to that group
//   win.playBook(bookId)            start (or resume) playback at once, nothing is opened (media buttons, notification, Auto)
//   win.openBookPlayer(bookId)      what tapping a tile does: load the title paused (position kept) and open Now Playing;
//                                   an ebook-only title opens its page instead
// Pages are plain Items with `required property` library, player, session, downloads, reader, win (this window).
// A page may define scrollToTop() and focusSearch(): the shell calls them when the active tab is tapped again.
ApplicationWindow {
    id: win
    property QtObject library
    property QtObject player
    property QtObject session
    property QtObject downloads
    property QtObject reader
    property QtObject cross                 // continue between listening and reading (CrossFormatService); null when absent
    property QtObject cast: null            // Cast (CastController in the core, RemoteCast in the UI process): devices, state, connect; null where casting is not built in
    property QtObject sync: null            // Sync now (SyncNow in the core, RemoteSync in the UI process): state, busy, error, syncNow(); null when absent
    readonly property alias continuity: continuityObj
    // `platform` (PlatformServices; null in mock mode): the system font scale and the app-info page
    property QtObject platform: null
    property QtObject invites: null            // abp::InviteIntake: an invite link opens the sign-in's invite steps; null in tests
    // `appInfo` (abp::AppInfo; MockAppInfo in mock mode): the version shown in Settings, About
    property QtObject appInfo: null
    // `updater` (UpdateChecker; MockUpdates in mock mode, null when absent): Settings, Updates (docs/updates.md)
    property QtObject updater: null
    readonly property alias prefs: prefsObj
    readonly property alias snackbar: snack
    readonly property alias sheetHost: sheets
    readonly property alias tabBar: bottomTabs
    readonly property alias navRail: rail

    // "system" | "light" | "dark": the render harness and tests force one; the phone follows the system
    property string colorScheme: "system"
    // null, or { top, bottom, left, right } in dp: tests and renders without a real status bar
    property var insetsOverride: null
    // Android's font scale (Qt.application.font ignores it, A0): follows platform.fontScale; renders and tests may set it
    property real fontScale: platform && platform.fontScale > 0 ? platform.fontScale : 1.0

    // "Continue offline" from the splash: the cached library without a session, until the restore decides
    property bool offlineMode: false
    readonly property bool loggedIn: (session ? session.loggedIn : false) || offlineMode
    // Signed out (expired session, Sign Out): no sheet may stay over the sign-in page, and after the next sign-in no page of the
    // previous account is left (R3U-10)
    onLoggedInChanged: { if (loggedIn) { signInChosen = false; Qt.callLater(askEbookSyncPassword) } else resetNavigation() }
    // The saved session is still being restored (core start, keychain, first /api/me): neither the sign-in page nor the
    // library yet. Sessions without a `ready` property (mocks) are always ready.
    readonly property bool sessionReady: session ? session.ready !== false : true
    property bool restoreGaveUp: false
    // "Sign in" was chosen on the splash: the core drops the restore (session.cancelRestore) and the form is usable; Continue offline stays
    // on offer until someone is signed in, although the restore no longer "gives up" (R3U-9)
    property bool signInChosen: false
    property int restoreCeilingMs: 10000
    readonly property bool restoring: !sessionReady && !restoreGaveUp && !offlineMode
    readonly property bool hasCachedCatalog: library !== null && library.count !== undefined && library.count > 0
    readonly property alias splash: splashItem          // test hook
    onSessionReadyChanged: if (sessionReady) { offlineMode = false; restoreGaveUp = false }
    Timer {
        interval: win.restoreCeilingMs
        running: !win.sessionReady && !win.restoreGaveUp
        onTriggered: win.restoreGaveUp = true
    }
    readonly property string sizeClass: Theme.sizeClass
    readonly property bool railMode: Theme.sizeClass !== "compact"

    // navigation state
    readonly property var tabs: [
        { key: "home", text: qsTr("Home"), glyph: "home" },
        { key: "library", text: qsTr("Library"), glyph: "shelf" },
        { key: "downloads", text: qsTr("Downloads"), glyph: "download", badge: downloadsBadge },
        { key: "settings", text: qsTr("Settings"), glyph: "sliders" }
    ]
    property int tabIndex: 0
    readonly property string currentTab: tabs[tabIndex].key
    readonly property StackView currentStack: [stackHome, stackLibrary, stackDownloads, stackSettings][tabIndex]
    readonly property int stackDepth: currentStack ? currentStack.depth : 0
    readonly property string downloadsBadge: downloads && downloads.activeCount > 0 ? String(downloads.activeCount) : ""
    readonly property bool nowPlayingOpen: nowPlayingSheet !== null && nowPlayingSheet.shown
    property var nowPlayingSheet: null

    width: 360
    height: 800
    visible: true
    // iOS (Qt 6.9+): draw under the status bar and home indicator; Theme.safe* come from SafeArea below
    flags: Qt.platform.os === "ios" ? (Qt.Window | Qt.ExpandedClientAreaHint) : Qt.Window
    color: Theme.window
    title: qsTr("Oriel")
    font.pointSize: Theme.basePt

    Prefs { id: prefsObj }

    // Listening and reading as one position (docs/sync.md): Listen, Resume, Read and the tiles start from the format used last
    Continuity {
        id: continuityObj
        player: win.player; reader: win.reader; library: win.library; cross: win.cross
        notify: function (text, action, cb) { win.showSnackbar(text, action, cb) }
    }

    // "Mark as finished / not finished" for books and series, with the Undo snackbar (docs/sync.md)
    FinishedActions {
        id: finishedObj
        library: win.library
        notify: function (text, action, cb) { win.showSnackbar(text, action, cb) }
    }
    readonly property alias finishedActions: finishedObj
    function markFinished(id, finished, title) { finishedObj.mark(id, finished, title && title.length ? title : (library && typeof library.titleOf === "function" ? library.titleOf(id) : "")) }
    // A whole series changes many books at once: ask first, naming how many.
    function markSeries(name, ids, finished) {
        var s = openSheet(confirmSheetC, {
            title: finished ? qsTr("Mark series as finished?") : qsTr("Mark series as not finished?"),
            message: finishedObj.seriesConfirm(name, ids, finished),
            confirmText: finished ? qsTr("Mark as finished") : qsTr("Mark as not finished") })
        if (s) s.confirmed.connect(function () { finishedObj.markAll(ids, finished, qsTr("“%1”").arg(name)) })
        return s
    }
    Component { id: confirmSheetC; ConfirmSheet {} }
    NotificationAsk { host: win; platform: win.platform; player: win.player; downloads: win.downloads }   // Android 13+: asks at the first Play or download (U6)

    // Settings the backend applies itself (the playback service must honour them with no UI on screen): pushed on start and on
    // every change. Objects that lack a property (the mocks) are skipped; a remote proxy keeps a value written before the core
    // is reachable and sends it on connect. Keys and units: docs/mobile/ipc-protocol.md.
    function pushSetting(obj, prop, v) { if (obj && obj[prop] !== undefined) obj[prop] = v }
    function applyBackendSettings() {
        pushSetting(player, "headsetMode", prefsObj.headsetButtons)
        pushSetting(player, "skipBackSec", prefsObj.skipBack)
        pushSetting(player, "skipForwardSec", prefsObj.skipForward)
        pushSetting(player, "pauseOnUnplug", prefsObj.pauseOnUnplug)
        pushSetting(player, "defaultRate", prefsObj.defaultRate)
        if (prefsObj.sleepMinutes > 0) pushSetting(player, "defaultSleepMinutes", prefsObj.sleepMinutes)
        pushSetting(downloads, "wifiOnly", prefsObj.wifiOnly)
    }
    Connections {
        target: prefsObj
        function onHeadsetButtonsChanged() { win.pushSetting(win.player, "headsetMode", prefsObj.headsetButtons) }
        function onSkipBackChanged() { win.pushSetting(win.player, "skipBackSec", prefsObj.skipBack) }
        function onSkipForwardChanged() { win.pushSetting(win.player, "skipForwardSec", prefsObj.skipForward) }
        function onPauseOnUnplugChanged() { win.pushSetting(win.player, "pauseOnUnplug", prefsObj.pauseOnUnplug) }
        function onDefaultRateChanged() { win.pushSetting(win.player, "defaultRate", prefsObj.defaultRate) }
        function onSleepMinutesChanged() { if (prefsObj.sleepMinutes > 0) win.pushSetting(win.player, "defaultSleepMinutes", prefsObj.sleepMinutes) }
        function onWifiOnlyChanged() { win.pushSetting(win.downloads, "wifiOnly", prefsObj.wifiOnly) }
    }
    // An invite link while someone is signed in: it is for a new account, which needs this one signed out first.
    Connections {
        target: win.invites
        ignoreUnknownSignals: true
        function onReceived() {
            if (!win.loggedIn) return
            win.invites.clear()
            win.showSnackbar(qsTr("That invite is for a new account. Sign out in Settings first, then open the link again."), "", null)
        }
    }
    // Ebook sync (BookBridge): the gateway profile filled in the address. The sign-in was tried against it (reader.offerCredentials); when
    // that did not work the password is the one thing left, asked once per launch through the Settings fields that are already filled in.
    property bool ebookSyncAsked: false
    function askEbookSyncPassword() {
        if (ebookSyncAsked || !loggedIn || !reader || !reader.needsPassword) return
        ebookSyncAsked = true
        showSnackbar(qsTr("Ebook sync: the server address is filled in. Add your ebook sync password in Settings."), qsTr("Settings"), function () { win.selectTab(3) })
    }
    Connections {
        target: win.reader
        ignoreUnknownSignals: true
        function onCredentialsAccepted() { win.showSnackbar(qsTr("Ebook sync is on."), "", null) }
        function onServerChanged() { Qt.callLater(win.askEbookSyncPassword) }
    }
    // "Position updated from <device>": another device moved the book that is parked here (docs/sync.md)
    Connections {
        target: win.player
        ignoreUnknownSignals: true
        function onNoticeChanged() { if (win.player && win.player.notice) win.showSnackbar(win.player.notice, "", null) }
    }
    Component.onCompleted: Qt.callLater(applyBackendSettings)
    // The once-per-launch update check (docs/updates.md): a few seconds after start; a no-op when the switch is off, within six
    // hours of the last check, or for a copy installed from Google Play.
    Timer {
        interval: 5000
        running: win.updater !== null && win.prefs.checkUpdates
        onTriggered: win.updater.checkOnStart(win.prefs.checkUpdates)
    }
    Connections {
        target: win.updater
        ignoreUnknownSignals: true
        function onUpdateFound(version) { win.showSnackbar(qsTr("Oriel %1 is available. See Settings.").arg(version), "", null) }
    }
    onPlayerChanged: Qt.callLater(applyBackendSettings)
    onDownloadsChanged: Qt.callLater(applyBackendSettings)
    // Sync now (docs/sync.md): pull-to-refresh on Home and Library, the Home button and the Settings row all come here. The result
    // is a notice when it was asked for outside Settings (which shows the state itself); an error offers Retry.
    readonly property bool syncing: sync !== null && sync.busy
    property bool syncAsked: false
    function syncNow() {
        if (!sync || sync.busy) return
        syncAsked = true
        sync.syncNow()
    }
    Connections {
        target: win.sync
        ignoreUnknownSignals: true
        function onChanged() {
            if (!win.syncAsked || win.sync.state === "syncing" || win.sync.state === "idle") return
            win.syncAsked = false
            if (win.currentTab === "settings" && win.stackDepth === 1) return
            if (win.sync.state === "synced") win.showSnackbar(qsTr("Synced just now"), "", null)
            else win.showSnackbar(qsTr("Sync failed: %1").arg(win.sync.error), qsTr("Retry"), function () { win.syncNow() })
        }
    }
    readonly property var pageProps: ({ library: library, player: player, session: session, downloads: downloads, reader: reader, win: win })

    // ---------------------------------------------------------------- theme bindings (desktop never runs these)
    Binding { target: Theme; property: "isMobile"; value: true }
    Binding { target: Theme; property: "tapToSeek"; value: prefsObj.tapToSeek }
    Binding { target: Theme; property: "showServerMarker"; value: prefsObj.showServerMarker }
    Binding { target: Theme; property: "reduceMotion"; value: prefsObj.reduceMotion }
    Binding { target: Theme; property: "bannerTakesTopInset"; value: topBanner.visible }
    SeekUndo { player: win.player; notify: function (text, action, cb) { win.showSnackbar(text, action, cb) } }
    // a Binding on a singleton does not hand the old value back when it goes (tests create and destroy windows)
    Component.onDestruction: {
        Theme.isMobile = Qt.platform.os === "android" || Qt.platform.os === "ios"
        Theme.fontScale = 1.0; Theme.windowWidth = 360; Theme.schemeOverride = "system"
        Theme.reduceMotion = false; Theme.bannerTakesTopInset = false
        Theme.safeTop = 0; Theme.safeBottom = 0; Theme.safeLeft = 0; Theme.safeRight = 0
    }
    Binding { target: Theme; property: "fontScale"; value: win.fontScale; when: win.fontScale !== 1.0 }
    Binding { target: Theme; property: "windowWidth"; value: win.width }
    Binding { target: Theme; property: "schemeOverride"; value: win.colorScheme }
    Binding { target: Theme; property: "safeTop"; value: win.insetsOverride ? win.insetsOverride.top : shell.SafeArea.margins.top }
    Binding { target: Theme; property: "safeBottom"; value: win.insetsOverride ? win.insetsOverride.bottom : shell.SafeArea.margins.bottom }
    Binding { target: Theme; property: "safeLeft"; value: win.insetsOverride ? win.insetsOverride.left : shell.SafeArea.margins.left }
    Binding { target: Theme; property: "safeRight"; value: win.insetsOverride ? win.insetsOverride.right : shell.SafeArea.margins.right }

    // Quick Controls take their colours from the window palette: hand them the tokens
    palette.window: Theme.window
    palette.windowText: Theme.text
    palette.base: Theme.base
    palette.alternateBase: Theme.alternateBase
    palette.text: Theme.text
    palette.button: Theme.schemeDark ? "#34363b" : "#e6e6ea"
    palette.buttonText: Theme.text
    palette.highlight: Theme.highlight
    palette.highlightedText: Theme.highlightedText
    palette.placeholderText: Theme.secondaryText
    palette.toolTipBase: Theme.surface
    palette.toolTipText: Theme.text
    palette.mid: Theme.separator
    palette.dark: Theme.separator
    palette.light: Theme.surface

    // ---------------------------------------------------------------- actions (the contract)
    function openBook(bookId) {
        currentStack.push(bookPageC, Object.assign({ bookId: bookId }, pageProps))
    }
    // A row of the downloads model. Its bookId is the download key: for an ebook "ebook:<item id>", which the library does not know,
    // so an ebook opens in the reader and its sheets belong to the library entry that owns the item (R3U-4).
    function downloadEntryId(row) {
        if (!row || row.isEbook !== true) return row ? row.bookId : ""
        var item = row.itemId || String(row.bookId).replace(/^ebook:/, "")
        return library && typeof library.entryOf === "function" ? (library.entryOf(item) || item) : item
    }
    function openDownload(row) {
        if (!row) return
        if (row.isEbook !== true) { openBook(row.bookId); return }
        if (!reader) return
        var item = row.itemId || String(row.bookId).replace(/^ebook:/, "")
        var entry = downloadEntryId(row)
        var fmt = (library && typeof library.ebookFormat === "function" && (library.ebookFormat(entry) || library.ebookFormat(item))) || "epub"
        continuity.read(entry, item, fmt)
        openReader(false)
    }
    function openGroup(kind, name) {
        currentStack.push(libraryPageC, Object.assign({ filterKind: kind, filterValue: name }, pageProps))
    }
    // Development and smoke-test driver (ABP_DEV_SHOT_PAGES in main.cpp, scripts/ios/sim-run.sh): one string to a place in the app.
    // "home" | "library" | "downloads" | "settings" | "nowplaying" | "reader" | "back" | "book:<id>" | "series:<name>"
    function navigate(key) {
        var i = tabs.findIndex(function (t) { return t.key === key })
        if (i >= 0) { tabIndex = i; return }
        if (key === "nowplaying") openNowPlaying()
        else if (key === "closeplayer") closeSheet()
        else if (key === "reader") openReader(false)
        else if (key === "back") { if (readerOpen) closeReader(); else if (currentStack.depth > 1) currentStack.pop() }
        else if (key.indexOf("ebook:") === 0) { if (reader) { reader.openEbookItem(key.substring(6), "epub"); openReader(false) } }
        else if (key.indexOf("book:") === 0) openBook(key.substring(5))
        else if (key.indexOf("series:") === 0) { tabIndex = 1; openGroup("series", key.substring(7)) }
    }
    // Nothing loaded yet (a first book: the core answers a moment after the tap): remember that the player should open, and open it
    // as soon as the book is there; an error or 15 s drop the wish (R3U-8).
    property bool openPlayerWhenReady: false
    Timer { id: openPlayerTimer; interval: 15000; onTriggered: win.openPlayerWhenReady = false }
    Connections {
        target: win.player
        ignoreUnknownSignals: true
        function onHasBookChanged() { if (win.openPlayerWhenReady && win.player.hasBook) win.openNowPlaying() }
        function onErrorChanged() { if (win.player.error) win.openPlayerWhenReady = false }
        // the remembered speed of a book applies whenever it is loaded, whoever started it (tile, headset, car, restart), not only
        // while Now Playing is open (R3U-30)
        function onBookIdChanged() {
            var id = win.player.bookId
            if (id && win.prefs.rateFor(id) !== win.player.rate) win.player.setRate(win.prefs.rateFor(id))
        }
    }
    function openNowPlaying() {
        if (!player) return
        if (!player.hasBook) {
            if (!player.error) { openPlayerWhenReady = true; openPlayerTimer.restart() }     // a load that already failed shows its error instead
            return
        }
        openPlayerWhenReady = false
        if (nowPlayingSheet) { if (!nowPlayingSheet.shown) nowPlayingSheet.open(); return }   // one at a time; reopen if it is closing
        nowPlayingSheet = openSheet(nowPlayingC, pageProps)
    }
    function openSheet(component, props) {
        var s = component.createObject(sheets, props || {})
        if (!s) { console.warn("openSheet: cannot create", component.errorString()); return null }
        // a plain content Item (not a BottomSheet): host it in a wrapper sheet
        if (s.closed === undefined) {
            var w = sheetWrapC.createObject(sheets, {})
            if (!w) { console.warn("openSheet: cannot wrap", sheetWrapC.errorString()); s.destroy(); return null }
            w.inner = s
            s = w
        }
        sheets.entries.push(s)
        s.closed.connect(function () {
            var i = sheets.entries.indexOf(s)
            if (i >= 0) sheets.entries.splice(i, 1)
            if (s === win.nowPlayingSheet) win.nowPlayingSheet = null
            shell.forceActiveFocus()      // the sheet held the focus; without it the Back key never reaches handleBack (R3U-2)
            s.destroy()
        })
        s.open()
        return s
    }
    function closeSheet() {
        var n = sheets.entries.length
        if (n > 0) sheets.entries[n - 1].close()
    }
    // A6: the full-screen reader above the tabs and the MiniPlayer (mobile/ReaderPage). followAudio: opened by Read Along.
    property bool readerOpen: false
    onReaderOpenChanged: if (!readerOpen) shell.forceActiveFocus()
    property bool readerFollow: false
    readonly property Item readerPage: readerHost.item     // the open ReaderPage, or null (tests, renders)
    function openReader(followAudio) { if (!reader) return; readerFollow = followAudio === true; readerOpen = true }
    function closeReader() { if (readerHost.item) readerHost.item.dropSheets(); readerOpen = false }
    function showSnackbar(text, actionText, actionCallback) {
        snack.liftTop = nowPlayingActionsTop()
        snack.show(text, actionText, actionCallback)
    }
    // Over Now Playing the notice must not cover its action tiles (Finished is the last one, right where Undo sits): the y the
    // tiles start at in the snackbar's parent, or -1 (no Now Playing, or no tiles on screen).
    function nowPlayingActionsTop() {
        var np = nowPlayingSheet
        if (!nowPlayingOpen || !np || typeof np.actionsTopIn !== "function" || !snack.parent) return -1
        return np.actionsTopIn(snack.parent)
    }
    // Starts or resumes a book at once, like the desktop openBook(); nothing is opened.
    function playBook(bookId) {
        if (!player) return
        if (continuity.active) { continuity.listen(bookId, true, prefs.rateFor(bookId), true); return }   // from where you stopped reading, when newer
        if (player.hasBook && player.bookId === bookId) { player.play(); return }
        continuity.lastLoadId = bookId
        player.loadBook(bookId)
        player.setRate(prefs.rateFor(bookId))
        player.play()
    }

    // A tap on a tile: load the title (resuming its saved position) WITHOUT playing and open the full-screen player.
    // Already loaded: state untouched. Ebook-only titles have no player, so they open their page.
    function openBookPlayer(bookId) {
        if (!player || (library && typeof library.isEbookOnly === "function" && library.isEbookOnly(bookId))) { openBook(bookId); return }
        if (continuity.active) continuity.listen(bookId, false, prefs.rateFor(bookId))   // paused: where you stopped reading, when that is newer
        else if (!(player.hasBook && player.bookId === bookId)) {
            // loadBook from a UI means "listen": the core plays the title as soon as it has loaded (CoreServer::playWhenLoaded).
            // A tile must only load it, paused.
            continuity.lastLoadId = bookId
            if (typeof player.loadBookParked === "function") player.loadBookParked(bookId)
            else player.loadBook(bookId)
            player.setRate(prefs.rateFor(bookId))
        }
        openNowPlaying()
    }

    // for tests and the render harness: every sheet and pushed page gone, Home showing
    function resetNavigation() {
        closeReader()
        for (var i = sheets.entries.length - 1; i >= 0; --i) sheets.entries[i].close()
        snack.dismiss()
        var all = [stackHome, stackLibrary, stackDownloads, stackSettings]
        for (var k = 0; k < all.length; ++k) if (all[k].depth > 1) all[k].pop(null, StackView.Immediate)
        tabIndex = 0
    }
    function selectTab(i) {
        if (i === tabIndex) { retap(); return }
        tabIndex = i
    }
    // the active tab was tapped again: back to its root, then to the top, then (Library) the search field
    property double lastRetap: 0
    function retap() {
        var st = currentStack
        if (st.depth > 1) { st.pop(null); return }
        var page = st.currentItem
        var now = Date.now()
        if (currentTab === "library" && now - lastRetap < 1500 && page && typeof page.focusSearch === "function") page.focusSearch()
        else if (page && typeof page.scrollToTop === "function") page.scrollToTop()
        lastRetap = now
    }

    // Back, in this order: the top sheet, then the tab's stack, then nothing (false: the system leaves the app).
    // Sheets close before pages pop because a sheet is drawn above the page it belongs to.
    function handleBack() {
        if (!loggedIn && !restoring && loginPage.visible && loginPage.back()) return true      // the sign-in steps: one step back
        for (var i = sheets.entries.length - 1; i >= 0; --i) {
            if (sheets.entries[i].shown) { sheets.entries[i].close(); return true }
        }
        if (readerOpen) { if (!(readerHost.item && readerHost.item.handleBack())) closeReader(); return true }
        if (currentStack && currentStack.depth > 1) { currentStack.pop(); return true }
        return false
    }

    // ---------------------------------------------------------------- shortcuts (tablets, Chromebooks)
    readonly property bool live: loggedIn && player && player.hasBook
    Shortcut { sequences: ["Space"]; enabled: win.live && !(win.activeFocusItem && win.activeFocusItem.checkable !== undefined); onActivated: continuityObj.togglePlay() }
    Shortcut { sequences: ["Left"]; enabled: win.live; onActivated: win.player.skip(-win.prefs.skipBack) }
    Shortcut { sequences: ["Right"]; enabled: win.live; onActivated: win.player.skip(win.prefs.skipForward) }
    Shortcut { sequences: ["["]; enabled: win.live; onActivated: win.player.setRate(win.prefs.steppedRate(win.player.rate, -1)) }
    Shortcut { sequences: ["]"]; enabled: win.live; onActivated: win.player.setRate(win.prefs.steppedRate(win.player.rate, 1)) }
    Shortcut { sequences: ["Ctrl+N"]; enabled: win.live; onActivated: win.nowPlayingOpen ? win.handleBack() : win.openNowPlaying() }
    Shortcut { sequences: ["Ctrl+1"]; enabled: win.loggedIn; onActivated: win.selectTab(0) }
    Shortcut { sequences: ["Ctrl+2"]; enabled: win.loggedIn; onActivated: win.selectTab(1) }
    Shortcut { sequences: ["Ctrl+3"]; enabled: win.loggedIn; onActivated: win.selectTab(2) }
    Shortcut { sequences: ["Ctrl+4", "Ctrl+,"]; enabled: win.loggedIn; onActivated: win.selectTab(3) }
    Shortcut { sequences: ["Ctrl+F"]; enabled: win.loggedIn; onActivated: { win.tabIndex = 1; var p = win.currentStack.currentItem; if (p && typeof p.focusSearch === "function") p.focusSearch() } }

    // ---------------------------------------------------------------- content
    Item {
        id: shell
        anchors.fill: parent
        focus: true
        // Android delivers the system back button as Key_Back; Escape does the same on a desktop window
        Keys.onBackPressed: event => event.accepted = win.handleBack()
        Keys.onEscapePressed: event => event.accepted = win.handleBack()

        OnboardingPage {
            id: loginPage
            anchors.fill: parent
            platform: win.platform
            reader: win.reader
            invites: win.invites
            visible: !win.loggedIn && !win.restoring
            session: win.session
            restoreGaveUp: win.restoreGaveUp
            // the note is part of the form (above its title), not a label floating over it: with the keyboard up at 360x640 it covered the title (R3U-9)
            note: win.restoreGaveUp && !win.loggedIn ? qsTr("Couldn’t read your saved sign-in yet. Sign in again, or wait: Oriel picks it up if it answers.") : ""
        }

        RestoreSplash {
            id: splashItem
            anchors.fill: parent
            touch: true
            visible: win.restoring
            canContinueOffline: win.hasCachedCatalog
            onContinueOffline: win.offlineMode = true
            onSignIn: {
                win.signInChosen = true
                win.restoreGaveUp = true
                if (win.session && typeof win.session.cancelRestore === "function") win.session.cancelRestore()      // the core stops restoring: the form is usable
            }
        }
        // the splash is gone for good once it gave up: the cached library stays one tap away
        Button {
            objectName: "gaveUpContinueOffline"
            visible: (win.restoreGaveUp || win.signInChosen) && !win.loggedIn && win.hasCachedCatalog
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: Theme.safeBottom + 12 }
            height: Theme.touchMin
            flat: true
            text: qsTr("Continue offline")
            onClicked: win.offlineMode = true
        }

        Item {
            id: app
            anchors.fill: parent
            visible: win.loggedIn && !win.readerOpen

            ColumnLayout {
                anchors.fill: parent
                spacing: 0
                RemoteAccessBanner {
                    id: topBanner
                    Layout.topMargin: Theme.safeTop + 4; Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter; Layout.bottomMargin: 4
                    session: win.session
                    touch: true
                    onOpenRequested: win.selectTab(3)
                }
                OfflineNotice {
                    Layout.fillWidth: true
                    Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter; Layout.bottomMargin: 4
                    session: win.session; library: win.library
                    touch: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 0
                    NavRail {
                        id: rail
                        visible: win.railMode
                        Layout.fillHeight: true
                        tabs: win.tabs
                        currentIndex: win.tabIndex
                        onTabClicked: i => win.selectTab(i)
                    }
                    StackLayout {
                        id: stackLayout
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.leftMargin: win.railMode ? 0 : Theme.safeLeft
                        Layout.rightMargin: Theme.safeRight
                        currentIndex: win.tabIndex
                        TabStack { id: stackHome; root: homePageC }
                        TabStack { id: stackLibrary; root: libraryPageC }
                        TabStack { id: stackDownloads; root: downloadsPageC }
                        TabStack { id: stackSettings; root: settingsPageC }
                    }
                }
                MiniPlayer {
                    id: mini
                    Layout.fillWidth: true
                    Layout.leftMargin: win.railMode ? 0 : 0
                    player: win.player
                    continuity: continuityObj
                    skipForward: win.prefs.skipForward
                    onOpenRequested: win.openNowPlaying()
                }
                PhoneTabBar {
                    id: bottomTabs
                    visible: !win.railMode
                    Layout.fillWidth: true
                    tabs: win.tabs
                    currentIndex: win.tabIndex
                    onTabClicked: i => win.selectTab(i)
                }
                // on tablets the rail replaces the bar; keep the gesture-bar inset under the MiniPlayer
                Item { visible: win.railMode; Layout.fillWidth: true; Layout.preferredHeight: Theme.safeBottom }
            }
        }

        Loader {
            id: readerHost
            property var host: win
            anchors.fill: parent
            z: 50
            active: win.readerOpen && win.loggedIn
            sourceComponent: readerPageC
        }

        // sheets (and Now Playing) sit above everything, tab bar included
        Item {
            id: sheets
            anchors.fill: parent
            z: 100
            property var entries: []
        }

        // Loading, buffering and a failed load, above every sheet (Now Playing included), below the snackbar (R3U-1)
        PlaybackStatus {
            id: playStatus
            z: 140
            visible: win.loggedIn && (failed || loading || buffering)
            anchors { top: parent.top; left: parent.left; right: parent.right
                      topMargin: Theme.safeTop + 8; leftMargin: Theme.gutter + Theme.safeLeft; rightMargin: Theme.gutter + Theme.safeRight }
            player: win.player
            touch: true
            canRetry: continuityObj.lastLoadId.length > 0
            onRetryRequested: { dismissed = true; continuityObj.listen(continuityObj.lastLoadId, true, win.prefs.rateFor(continuityObj.lastLoadId)) }
        }

        // The snackbar sits above the reader and the sheets (Now Playing included): "Resumed from where you stopped reading" appears
        // exactly while one of them is on screen. Over them it rests at the bottom edge; on a tab it sits above the tab bar and MiniPlayer.
        Snackbar {
            id: snack
            z: 150
            readonly property bool overlaid: win.readerOpen || win.nowPlayingOpen
            property real liftTop: -1       // set per notice: stay above this y (the Now Playing tiles); -1 = rest at the bottom
            width: Math.min(parent.width - 2 * Theme.gutter, 560)
            x: (parent.width - width) / 2
            readonly property real restY: parent.height - height - 8 - (overlaid ? Theme.safeBottom + 8
                                                      : (win.railMode ? Theme.safeBottom : bottomTabs.height) + (mini.visible ? mini.height : 0))
            y: liftTop >= 0 && win.nowPlayingOpen ? Math.min(restY, liftTop - height - 8) : restY
        }
    }

    // one StackView per tab; the tab's root page is pushed once. Pages are opaque, so a short slide, no cross-fade.
    component TabStack: StackView {
        property Component root
        Component.onCompleted: push(root, win.pageProps, StackView.Immediate)
        pushEnter: Transition { NumberAnimation { property: "x"; from: width * 0.25; to: 0; duration: Theme.ms(140); easing.type: Easing.OutCubic } NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.ms(140) } }
        pushExit: Transition { NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.ms(140) } }
        popEnter: Transition { NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.ms(140) } }
        popExit: Transition { NumberAnimation { property: "x"; from: 0; to: width * 0.25; duration: Theme.ms(140); easing.type: Easing.InCubic } NumberAnimation { property: "opacity"; from: 1; to: 0; duration: Theme.ms(140) } }
    }

    // ---------------------------------------------------------------- page components
    Component { id: homePageC; HomePage {} }
    Component { id: libraryPageC; LibraryPage {} }
    Component { id: downloadsPageC; DownloadsPage {} }
    Component { id: settingsPageC; SettingsPage {} }
    Component { id: bookPageC; BookPage {} }
    Component { id: readerPageC; ReaderPage { reader: readerHost.host.reader; player: readerHost.host.player; platform: readerHost.host.platform; prefs: readerHost.host.prefs; win: readerHost.host; followAudio: readerHost.host.readerFollow } }
    Component { id: nowPlayingC; NowPlayingHost {} }
    Component { id: sheetWrapC; SheetWrap {} }
}
