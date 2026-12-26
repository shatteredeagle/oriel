// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import "../../qml/mock"
import "../../qml/components"
import "../../qml/mobile"

// Test and render host for the phone library screens: the five mock objects, a stand-in for the
// MobileWindow contract (openBook, openGroup, openSheet, openNowPlaying, showSnackbar, closeSheet) that
// records what the pages ask for, and one page in a StackView. M1's real MobileWindow replaces it in the app.
ApplicationWindow {
    id: host
    width: 360
    height: 800
    visible: true
    color: Theme.base

    property string page: "library"        // "library" | "book"
    property string bookId: ""
    property string filterKind: ""
    property string filterValue: ""
    property string section: "books"
    property string viewMode: "grid"
    property string statusFilter: "all"
    property string query: ""
    property var calls: []                  // [{ name, args }]
    property var sheet: null                // the open sheet content item
    readonly property alias library: lib
    readonly property alias player: pl
    readonly property alias session: sess
    readonly property alias downloads: dl
    readonly property alias reader: rd
    readonly property alias activePage: pageLoader.item
    readonly property alias sheetLayer: sheetHost

    MockLibrary { id: lib; libraryId: sess.currentLibraryId }
    MockSession { id: sess }
    MockDownloads { id: dl; library: lib }
    MockReader { id: rd }
    MockPlayer { id: pl; library: lib }

    function bid(prefix) {
        for (var i = 0; i < lib.count; ++i) if (lib.get(i).title.indexOf(prefix) === 0) return lib.get(i).bookId
        return ""
    }
    // The demo set: Emma and Persuasion are ebooks only, Pride and Prejudice and The Prince and the Pauper
    // have an ebook beside the audio, the rest are audiobooks.
    function seed() {
        lib.ebookOnlyIds = [bid("Emma"), bid("Persuasion")]
        lib.withEbookIds = [bid("Pride"), bid("The Prince")]
        var eb = {}
        eb[bid("The Prince")] = 0.12
        eb[bid("Emma")] = 0.34
        lib.ebookProgressById = eb
        dl.seed([bid("Dracula"), bid("Frankenstein"), bid("Pride"), bid("The Time Machine"), bid("Alice")])
        dl.download(dl.ebookKey(bid("The Prince")))
        dl.model.setProperty(dl._row(dl.ebookKey(bid("The Prince"))), "status", "done")
        dl.model.setProperty(dl._row(dl.ebookKey(bid("The Prince"))), "progress", 1)
        dl.revision++
        pl.loadBook(bid("The Prince")); pl.seek(pl.durationSec * 0.72)
    }
    Component.onCompleted: seed()

    // ---- the MobileWindow contract
    function log(name, args) { calls = calls.concat([{ name: name, args: args }]) }
    function lastCall(name) { for (var i = calls.length - 1; i >= 0; --i) if (calls[i].name === name) return calls[i]; return null }
    function countCalls(name) { var n = 0; for (var i = 0; i < calls.length; ++i) if (calls[i].name === name) ++n; return n }
    function openBook(id) { log("openBook", [id]); showBook(id) }
    function openBookPlayer(id) { log("openBookPlayer", [id]) }       // a tile tap on the phone: full player, nothing plays
    function openNowPlaying() { log("openNowPlaying", []) }
    function openReader() { log("openReader", []) }
    property string snackAction: ""
    property var snackCallback: null
    function showSnackbar(text, actionText, cb) { snackAction = actionText || ""; snackCallback = cb || null; log("showSnackbar", [text]) }
    // "Mark as finished": the same helper the window owns, so the pages find win.finishedActions
    FinishedActions { id: fin; library: lib; notify: function (t, a, cb) { host.showSnackbar(t, a, cb) } }
    readonly property alias finishedActions: fin
    function markFinished(id, finished, title) { fin.mark(id, finished, title && title.length ? title : lib.titleOf(id)) }
    function markSeries(name, ids, finished) { log("markSeries", [name, ids.length, finished]) }
    function openGroup(kind, name) { log("openGroup", [kind, name]); showGroup(kind, name) }
    function openSheet(comp, props) {
        closeSheet()
        sheet = comp.createObject(sheetBody, props)
        var s = sheet
        s.width = Qt.binding(function () { return sheetBody.width })
        s.height = Qt.binding(function () { return s.implicitHeight })
        sheetHost.visible = true
        return s
    }
    function closeSheet() {
        if (sheet) { sheet.destroy(); sheet = null }
        sheetHost.visible = false
        log("closeSheet", [])
    }

    // a new page instance each time, like a push on the StackView
    function reloadPage() { pageLoader.active = false; pageLoader.active = true }
    function popPage() { pageLoader.active = false }     // the page leaves the stack
    function showBook(id) { bookId = id; page = "book"; reloadPage() }
    function showGroup(kind, name) { filterKind = kind; filterValue = name; page = "library"; reloadPage() }
    function showLibrary() { filterKind = ""; filterValue = ""; page = "library"; reloadPage() }

    Component {
        id: libraryC
        LibraryPage {
            queryDelay: 0
            library: lib; player: pl; session: sess; downloads: dl; reader: rd; win: host
            filterKind: host.filterKind; filterValue: host.filterValue
            section: host.section; viewMode: host.viewMode; statusFilter: host.statusFilter
            Component.onCompleted: if (host.query.length) { focusSearch(); searchField.text = host.query }
        }
    }
    Component {
        id: bookC
        BookPage { library: lib; player: pl; session: sess; downloads: dl; reader: rd; win: host; bookId: host.bookId }
    }
    Loader {
        id: pageLoader
        anchors.fill: parent
        sourceComponent: host.page === "book" ? bookC : libraryC
    }

    // bottom sheet stand-in: scrim plus a rounded surface, closes on a scrim tap
    Item {
        id: sheetHost
        anchors.fill: parent
        visible: false
        z: 10
        Rectangle { anchors.fill: parent; color: Qt.alpha("black", 0.4); TapHandler { onTapped: host.closeSheet() } }
        Rectangle {
            id: sheetSurface
            anchors.bottom: parent.bottom
            width: parent.width
            height: Math.min(parent.height * 0.9, sheetBody.childrenRect.height + 24)
            radius: 16
            color: Theme.window
            Rectangle { x: 0; y: parent.height - 16; width: parent.width; height: 16; color: parent.color }
            Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: 8; width: 32; height: 4; radius: 2; color: Theme.separator }
            Item { id: sheetBody; x: 0; y: 20; width: parent.width; height: host.height * 0.9 - 44 }   // not parent.height: the surface is sized from its content (a binding loop)
        }
    }
}
