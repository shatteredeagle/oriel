// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "../components"
import "../components/Fmt.js" as Fmt
import "Status.js" as St

// Home (android-design.md 4.2): Continue (up to 10, large covers, progress line, "Listened 40% · Read 12%"),
// Downloaded (if any), Recently added. A tap on a Continue cover with audio starts playback at once and opens nothing;
// a tap on the text opens the title page. Pull down (or the Refresh button) refreshes the catalogue.
Rectangle {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    color: Theme.window

    readonly property real cardW: Theme.sizeClass === "compact" ? 160 : 200
    readonly property int shelfLimit: 10
    property var continueRows: []
    property var recentRows: []
    property var byId: ({})
    property bool localRefreshing: false         // only when the window has no sync object (mocks, old core)
    // the core's Sync now when there is one (docs/sync.md), else the older library refresh
    readonly property bool refreshing: win && win.sync ? win.syncing : localRefreshing
    readonly property alias flick: scroller
    property var downloadedRows: []
    readonly property int downloadedCount: downloadedRows.length

    function scrollToTop() { scroller.contentY = -scroller.topMargin }
    function refresh() {
        if (refreshing) return
        if (win && win.sync) { win.syncNow(); return }
        localRefreshing = true
        if (session && typeof session.refresh === "function") session.refresh()
        else if (library && typeof library.refresh === "function") library.refresh()
        else if (session && typeof session.selectLibrary === "function") session.selectLibrary(session.currentLibraryId)
        refreshTimer.restart()
    }
    Timer { id: refreshTimer; interval: 1200; onTriggered: root.localRefreshing = false }

    // Rows come from the model roles only (like AppWindow's stats), so the real LibraryModel works the same as the mock.
    DelegateModel {
        id: src
        model: root.library
        delegate: Item {}
        items.onChanged: root.recompute()
    }
    function recompute() {
        var rows = [], map = {}, n = src.items.count
        for (var i = 0; i < n; ++i) {
            var m = src.items.get(i).model
            var r = { bookId: m.bookId, title: m.title, author: m.author, coverUrl: m.coverUrl, progress: m.progress,
                      isFinished: m.isFinished, addedAt: m.addedAt, durationSec: m.durationSec,
                      series: m.series || "", ebookProgress: m.ebookProgress || 0, hasEbook: m.hasEbook === true, hasAudio: m.hasAudio !== false,
                      lastUpdate: m.lastUpdate || 0 }
            rows.push(r); map[r.bookId] = r
        }
        var loaded = player && player.hasBook ? String(player.bookId) : ""
        var cont = rows.filter(function (r) { return (r.progress > 0 || r.ebookProgress > 0) && !r.isFinished })
        // most recent first: the book that is loaded, then by the model's lastUpdate role (ms; 0 = unknown, keeps model order)
        cont.sort(function (a, b) {
            if (a.bookId === loaded) return -1
            if (b.bookId === loaded) return 1
            return b.lastUpdate - a.lastUpdate
        })
        continueRows = cont.slice(0, shelfLimit)
        recentRows = rows.slice().sort(function (a, b) { return b.addedAt - a.addedAt }).slice(0, shelfLimit)
        byId = map
    }
    // finished downloads, from the downloads model (ListModel and the C++ model both have get(row))
    function recomputeDownloads() {
        var rows = []
        var m = downloads ? downloads.model : null
        for (var i = 0; m && i < m.count && rows.length < shelfLimit; ++i) {
            var r = m.get(i)
            if (r.status === "done") rows.push({ bookId: r.bookId, title: r.title, author: r.author, coverUrl: r.coverUrl, sizeBytes: r.sizeBytes, isEbook: r.isEbook === true, itemId: r.itemId || "" })
        }
        downloadedRows = rows
    }
    Component.onCompleted: { recompute(); recomputeDownloads() }
    Connections { target: root.downloads; ignoreUnknownSignals: true; function onRevisionChanged() { root.recomputeDownloads() } }
    Connections { target: root.downloads ? root.downloads.model : null; ignoreUnknownSignals: true
        function onRowsInserted() { root.recomputeDownloads() }
        function onRowsRemoved() { root.recomputeDownloads() }
        function onModelReset() { root.recomputeDownloads() }
        function onDataChanged() { root.recomputeDownloads() } }
    Connections { target: root.player; ignoreUnknownSignals: true; function onBookIdChanged() { root.recompute() } }
    // progress, finished and lastUpdate change in place (dataChanged, no reset): the Continue shelf must follow
    Connections { target: root.library; ignoreUnknownSignals: true; function onDataChanged() { Qt.callLater(root.recompute) } }

    function cardStatus(r) { return St.status(r.progress, r.isFinished, r.durationSec, r.ebookProgress, r.hasEbook) }
    // Long press on a tile (and the accessible "more actions" element): the same sheet the library tiles open.
    function openBookSheet(id) {
        if (!win || typeof win.openSheet !== "function") return null
        var m = byId[id]
        var title = m ? m.title : "", author = m ? m.author : "", series = m ? m.series : ""
        if (!m && downloads && downloads.model) {            // a downloaded title the library has not listed (offline)
            for (var i = 0; i < downloads.model.count; ++i) {
                var r = downloads.model.get(i)
                if (r.bookId === id) { title = r.title; author = r.author; break }
            }
        }
        return win.openSheet(bookSheetC, { win: win, library: library, player: player, downloads: downloads, reader: reader,
                                           bookId: id, title: title, author: author, series: series })
    }
    Component { id: bookSheetC; BookSheet {} }
    function playOrOpen(r) { if (r.hasAudio) win.openBookPlayer(r.bookId); else win.openBook(r.bookId) }

    FontMetrics { id: fm; font.pointSize: Theme.basePt }
    FontMetrics { id: fmSmall; font.pointSize: Theme.smallPt }
    // text area under a cover: title (2 lines) and status (2 lines), the same for every card so the shelf has one height
    readonly property real textH: Math.max(Theme.touchMin, fm.lineSpacing * 2 + fmSmall.lineSpacing + 12)

    TopBar {
        id: bar
        width: parent.width
        title: qsTr("Home")
        IconButton {
            enabled: !root.refreshing
            glyph: "retry"
            tip: root.refreshing ? qsTr("Syncing") : qsTr("Sync now")
            onClicked: root.refresh()
        }
    }

    Flickable {
        id: scroller
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        contentWidth: width
        contentHeight: col.implicitHeight + Theme.gutter
        boundsBehavior: Flickable.DragOverBounds
        flickableDirection: Flickable.VerticalFlick
        clip: true
        ScrollBar.vertical: ScrollBar {}
        PullRefresh { flick: scroller; busy: root.refreshing; onRequested: root.refresh() }
        Accessible.role: Accessible.Pane
        Accessible.name: qsTr("Home")

        ColumnLayout {
            id: col
            width: scroller.width
            spacing: 4

            // ---------------------------------------------------------------- shelves
            component Shelf: ColumnLayout {
                id: shelf
                property alias title: heading.text
                property alias model: strip.model
                property alias delegate: strip.delegate
                property bool shown: true
                Layout.fillWidth: true
                Layout.topMargin: 12
                spacing: 8
                visible: shown
                Label {
                    id: heading
                    Layout.leftMargin: Theme.gutter
                    font.pointSize: Theme.basePt * 1.2
                    font.weight: Font.DemiBold
                    color: Theme.text
                    Accessible.role: Accessible.Heading
                }
                ListView {
                    id: strip
                    Layout.fillWidth: true
                    Layout.preferredHeight: root.cardW + 8 + root.textH + 2
                    orientation: ListView.Horizontal
                    spacing: 12
                    leftMargin: Theme.gutter
                    rightMargin: Theme.gutter
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    Accessible.role: Accessible.List
                    Accessible.name: heading.text
                }
            }

            component BookCard: Item {
                id: card
                property string bookId
                property string title
                property string author
                property url coverUrl
                property string status
                property real progress: -1          // 0..1 draws the line over the cover; -1 none
                property bool hasAudio: true
                property bool downloaded: false
                signal play()
                signal open()
                signal more()                       // long press, or the accessible "more actions" element
                width: root.cardW
                height: coverBtn.height + 8 + textBtn.height

                AbstractButton {
                    id: coverBtn
                    width: root.cardW; height: root.cardW
                    Accessible.name: qsTr("Open %1").arg(Fmt.cleanTitle(card.title))
                                     + (card.status.length ? ", " + card.status : "") + (card.downloaded ? qsTr(", downloaded") : "")
                    Accessible.role: Accessible.Button
                    onClicked: card.play()
                    onPressAndHold: card.more()
                    contentItem: Item {
                        CoverImage {
                            anchors.fill: parent
                            title: card.title; author: card.author; source: card.coverUrl
                            radius: 8
                            Accessible.ignored: true
                        }
                        Rectangle {          // hairline instead of a shadow
                            anchors.fill: parent; radius: 8; color: "transparent"
                            border.width: 1; border.color: Theme.coverEdge
                        }
                        ThinProgress {
                            visible: card.progress >= 0
                            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                            anchors.margins: 8
                            thickness: 4
                            value: card.progress
                            Accessible.ignored: true
                        }
                        Rectangle {          // play badge, a filled circle with the glyph: also readable in the grayscale
                            visible: card.hasAudio
                            width: 40; height: 40; radius: 20
                            anchors.right: parent.right; anchors.bottom: parent.bottom
                            anchors.margins: card.progress >= 0 ? 16 : 8
                            color: Theme.surface
                            border.width: 1; border.color: Theme.separator
                            Glyph { anchors.centerIn: parent; width: 22; height: 22; name: "play"; color: Theme.text }
                        }
                    }
                    background: Rectangle { radius: 8; color: "transparent"; border.width: coverBtn.visualFocus ? 2 : 0; border.color: Theme.highlight }
                }
                // Screen readers have no long press: this 48 dp element opens the same sheet. It has no touch handling
                // of its own, so a finger still reaches the cover underneath.
                Item {
                    objectName: "tileMore"
                    width: 48; height: 48
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("More actions for %1").arg(Fmt.cleanTitle(card.title))
                    Accessible.onPressAction: card.more()
                }
                AbstractButton {
                    id: textBtn
                    y: coverBtn.height + 8
                    width: root.cardW
                    height: root.textH
                    Accessible.name: qsTr("Open %1").arg(Fmt.cleanTitle(card.title))
                    Accessible.role: Accessible.Button
                    onClicked: card.open()
                    onPressAndHold: card.more()
                    contentItem: Column {
                        id: textCol
                        spacing: 2
                        Label {
                            textFormat: Text.PlainText
                            width: parent.width
                            text: Fmt.cleanTitle(card.title)
                            font.weight: Font.DemiBold
                            maximumLineCount: 2; wrapMode: Text.Wrap; elide: Text.ElideRight
                            color: Theme.text
                            Accessible.ignored: true
                        }
                        Label {
                            textFormat: Text.PlainText
                            width: parent.width
                            text: card.status
                            font.pointSize: Theme.smallPt
                            maximumLineCount: 1; elide: Text.ElideRight
                            color: Theme.secondaryText
                            Accessible.ignored: true
                        }
                    }
                    background: Rectangle { color: textBtn.down ? Theme.hover : "transparent"; radius: 6 }
                }
            }

            Shelf {
                id: continueShelf
                title: qsTr("Continue")
                shown: root.continueRows.length > 0      // empty: the "Nothing in progress" block below stands in for it
                model: root.continueRows
                delegate: BookCard {
                    required property var modelData
                    bookId: modelData.bookId; title: modelData.title; author: modelData.author; coverUrl: modelData.coverUrl
                    status: root.cardStatus(modelData)
                    progress: modelData.hasAudio ? modelData.progress : modelData.ebookProgress
                    hasAudio: modelData.hasAudio
                    downloaded: root.downloads ? root.downloads.stateOf(modelData.bookId) === "done" : false
                    onPlay: root.playOrOpen(modelData)
                    onOpen: root.win.openBook(modelData.bookId)
                    onMore: root.openBookSheet(modelData.bookId)
                }
            }
            // nothing in progress: say what to do, with a thumb-sized action
            ColumnLayout {
                visible: root.continueRows.length === 0 && root.library !== null && root.recentRows.length > 0
                Layout.fillWidth: true
                Layout.margins: Theme.gutter
                spacing: 8
                Label { textFormat: Text.PlainText; text: qsTr("Continue"); font.pointSize: Theme.basePt * 1.2; font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText
                    text: qsTr("Nothing in progress. Books you start appear here, so you can pick up where you left off.")
                }
                Button { text: qsTr("Browse Library"); Layout.minimumHeight: Theme.touchMin; onClicked: root.win.selectTab(1); Accessible.name: qsTr("Browse the library") }
            }

            Shelf {
                id: downloadedShelf
                title: qsTr("Downloaded")
                shown: root.downloadedRows.length > 0
                model: root.downloadedRows
                delegate: BookCard {
                    required property var modelData
                    bookId: modelData.bookId; title: modelData.title; author: modelData.author; coverUrl: modelData.coverUrl
                    downloaded: true
                    status: qsTr("Downloaded \u00b7 %1").arg(St.sizeText(modelData.sizeBytes))
                    hasAudio: !modelData.isEbook
                    onPlay: if (modelData.isEbook) root.win.openDownload(modelData); else root.win.openBookPlayer(modelData.bookId)
                    onOpen: root.win.openDownload(modelData)
                    onMore: root.openBookSheet(root.win.downloadEntryId(modelData))
                }
            }

            Shelf {
                title: qsTr("Recently added")
                shown: root.recentRows.length > 0
                model: root.recentRows
                delegate: BookCard {
                    required property var modelData
                    bookId: modelData.bookId; title: modelData.title; author: modelData.author; coverUrl: modelData.coverUrl
                    status: Fmt.authors(modelData.author).join(", ")
                    hasAudio: modelData.hasAudio
                    downloaded: root.downloads ? root.downloads.stateOf(modelData.bookId) === "done" : false
                    onPlay: root.playOrOpen(modelData)
                    onOpen: root.win.openBook(modelData.bookId)
                    onMore: root.openBookSheet(modelData.bookId)
                }
            }

            EmptyState {
                // A failed or running load is not an empty library (the first screen said "empty" while the load had failed).
                readonly property string loadError: root.library && typeof root.library.error === "string" ? root.library.error : ""
                readonly property bool loading: !!root.library && root.library.loading === true
                visible: root.library !== null && root.recentRows.length === 0
                Layout.fillWidth: true
                Layout.preferredHeight: 280
                heading: loadError.length ? qsTr("Can’t load your library") : loading ? qsTr("Loading your library") : qsTr("Your library is empty")
                body: loadError.length ? loadError
                    : loading ? qsTr("This takes a moment the first time.")
                    : qsTr("Pull down to refresh, or check that the server has books in this library.")
                actionText: loadError.length && !loading ? qsTr("Try again") : ""
                onAction: root.refresh()
            }
            Item { Layout.preferredHeight: 8 }
        }
    }
}
