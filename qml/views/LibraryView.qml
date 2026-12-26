// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// Cover grid or table of books from a model with the abp::LibraryModel roles
// (bookId title author narrator series durationSec coverUrl progress
// isFinished addedAt).
Rectangle {
    id: root
    property QtObject library
    property QtObject downloads            // may be null
    property int sortKey: -1               // -1: the model cannot sort, so no header arrows
    property bool sortDescending: false
    property string playingId: ""
    property string mode: "grid"        // "grid" | "list"
    property string query: ""
    property string kind: "all"         // "all" | "continue" | "author" | "series"
    property string kindValue: ""
    // The library's own state (the phone's three-way empty state, mobile/LibraryPage.qml): still loading, failed, or really empty
    readonly property int totalCount: library && library.count !== undefined ? library.count : 0
    readonly property bool loading: !!library && library.loading === true
    readonly property string loadError: library && typeof library.error === "string" ? library.error : ""
    readonly property bool loadFailed: loadError.length > 0 && totalCount === 0
    readonly property bool loadingFirst: loading && totalCount === 0 && !loadFailed
    readonly property int shownCount: mode === "grid" ? gridModel.shownCount : listModel.shownCount
    signal openBook(string bookId)
    signal readBook(string bookId)      // read the entry's ebook without audio
    signal readAlong(string bookId)     // listen and follow along in the reader
    signal showFiltered(string kind, string value)
    signal markFinished(string bookId, bool finished)           // the menu's "Mark as finished / not finished" (wanted state)
    signal markSeries(string name, var bookIds, bool finished)  // the series banner's button; the window confirms and acts
    signal sortBy(int key)
    readonly property bool seriesPage: kind === "series"
    readonly property bool offline: Fmt.libraryOffline(library)      // books that are not downloaded cannot play: they are dimmed and say so

    function dlState(id) {
        if (!downloads) return ""
        var r = downloads.revision        // makes callers re-evaluate when downloads change
        return downloads.stateOf(id)
    }
    // a downloaded ebook-only item is the ebook file; an audiobook shows its audio download
    function dlStateOfItem(id) {
        return downloads && downloads.ebookKey && ebookOnlyBook(id) ? dlState(downloads.ebookKey(id)) : dlState(id)
    }
    function ebookOnlyBook(id) { return library && typeof library.isEbookOnly === "function" && library.isEbookOnly(id) }
    function hasEbookBook(id) { return library && typeof library.hasEbook === "function" && library.hasEbook(id) }
    function ebookItemOf(id) { return library && typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(id) : id }
    // atItem: opened from the keyboard (the Menu key): the menu opens at the focused item, not wherever the mouse happens to be (R3U-18e)
    function popupFor(item, row, atItem) {
        menu.ebookOnly = ebookOnlyBook(row.bookId)
        menu.hasEbook = hasEbookBook(row.bookId)
        menu.book = { bookId: row.bookId, title: row.title, author: row.author, series: row.series, ebookItemId: ebookItemOf(row.bookId), finished: row.isFinished === true }
        if (atItem === true) menu.popup(item, item.width / 2, item.height / 2)
        else menu.popup()
    }
    readonly property alias bookMenu: menu          // test hook
    function closeMenu() { menu.close() }
    function openMenuForRow(i, x, y) {         // render harness and tests
        var m = library.get(i)
        menu.ebookOnly = ebookOnlyBook(m.bookId)
        menu.hasEbook = hasEbookBook(m.bookId)
        menu.book = { bookId: m.bookId, title: m.title, author: m.author, series: m.series, ebookItemId: ebookItemOf(m.bookId), finished: m.isFinished === true }
        menu.popup(root, x, y)
    }
    BookMenu {
        id: menu
        downloads: root.downloads
        canMark: !!root.library && typeof root.library.markFinished === "function"
        onMarkFinished: (id, finished) => root.markFinished(id, finished)
        onPlay: id => root.openBook(id)
        onRead: id => root.readBook(id)
        onReadAlong: id => root.readAlong(id)
        onShowFiltered: (kind, value) => root.showFiltered(kind, value)
        onRemoveDownloadRequested: (key, title) => removeDl.ask(key, title)
    }
    RemoveDownloadDialog { id: removeDl; downloads: root.downloads }
    readonly property alias removeDialog: removeDl

    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Books")

    function matches(m) {
        if (kind === "continue" && !((m.progress > 0 || m.ebookProgress > 0) && !m.isFinished)) return false
        if (kind === "author" && Fmt.authors(m.author).indexOf(kindValue) < 0) return false
        if (kind === "series" && Fmt.seriesName(m.series) !== kindValue) return false
        var words = query.toLowerCase().split(/\s+/)
        var hay = (m.title + " " + m.author + " " + m.narrator + " " + m.series).toLowerCase()
        for (var i = 0; i < words.length; ++i) {
            var w = words[i]
            if (!w.length) continue
            if (w.indexOf("format:") === 0) {          // format:ebook / format:audio narrow to one format
                var f = w.slice(7)
                if ((f === "ebook" || f === "ebooks") && m.hasEbook !== true) return false
                if (f === "audio" && m.hasAudio === false) return false
                if (f === "ebook" || f === "ebooks" || f === "audio" || f === "") continue
            }
            if (hay.indexOf(w) < 0) return false
        }
        return true
    }
    // With the real model the search and the kind filter run in C++ (abp::LibraryViewModel, one per view); the JavaScript predicate
    // above serves a model that cannot (the mock). R3U-11: a keystroke in a 5,000-book library was 0.6 to 1.4 s of JavaScript.
    readonly property QtObject nativeView: library && typeof library.createView === "function" ? library.createView() : null
    Binding { target: root.nativeView; property: "query"; value: root.query; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    Binding { target: root.nativeView; property: "kind"; value: root.kind; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    Binding { target: root.nativeView; property: "kindValue"; value: root.kindValue; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    // the model the lists and the series banner read: the narrowed one
    readonly property QtObject viewModel: nativeView ? nativeView : library
    function refreshAll() { gridModel.refresh(); listModel.refresh() }
    onQueryChanged: refreshAll()
    onKindChanged: refreshAll()
    onKindValueChanged: refreshAll()

    function status(progress, finished, durationSec, ebookProgress, hasEbook) {
        if (finished) return qsTr("Finished")
        if (durationSec > 0 && hasEbook === true) {    // both formats: show where each stands
            var parts = []
            if (progress > 0) parts.push(qsTr("Listened %1%").arg(Math.round(progress * 100)))
            if (ebookProgress > 0) parts.push(qsTr("Read %1%").arg(Math.round(ebookProgress * 100)))
            return parts.length ? parts.join(" · ") : Fmt.duration(durationSec)
        }
        if (durationSec <= 0)     // no audio: an ebook, whose progress is how much has been read
            return progress > 0 ? qsTr("Ebook · %1% read").arg(Math.round(progress * 100)) : qsTr("Ebook")
        if (progress > 0) return qsTr("%1% · %2 left").arg(Math.round(progress * 100)).arg(Fmt.duration(durationSec * (1 - progress)))
        return Fmt.duration(durationSec)
    }

    function formatName(audio, ebook) {
        return audio && ebook ? qsTr("audiobook and ebook") : ebook ? qsTr("ebook") : qsTr("audiobook")
    }
    // small format glyphs: headphones (audio), book (ebook) or both
    component FormatGlyphs: Row {
        property bool audio: true
        property bool ebook: false
        property color glyphColor: Theme.secondaryText
        property int size: 14
        spacing: 3
        Glyph { visible: parent.audio; width: parent.size; height: parent.size; name: "headphones"; stroke: 2; color: parent.glyphColor }
        Glyph { visible: parent.ebook; width: parent.size; height: parent.size; name: "ebook"; stroke: 2; color: parent.glyphColor }
    }

    FilteredModel {
        id: gridModel
        active: root.mode === "grid"
        passAll: root.nativeView !== null
        model: root.viewModel
        predicate: root.matches
        delegate: gridDelegate
    }
    FilteredModel {
        id: listModel
        active: root.mode === "list"
        passAll: root.nativeView !== null
        model: root.viewModel
        predicate: root.matches
        delegate: rowDelegate
    }

    // ---------------------------------------------------------------- grid
    GridView {
        id: grid
        visible: root.mode === "grid" && gridModel.shownCount > 0
        anchors.fill: parent
        readonly property int pad: 16
        readonly property int cols: Math.max(2, Math.floor((width - 2 * pad) / 176))
        leftMargin: pad; rightMargin: pad; topMargin: 12; bottomMargin: 12
        cellWidth: Math.floor((width - 2 * pad) / cols)
        cellHeight: cellWidth + 74
        clip: true
        model: gridModel
        currentIndex: -1
        keyNavigationEnabled: true
        activeFocusOnTab: true
        reuseItems: true
        // series page: the banner is the grid's header, so it scrolls away with the books
        header: root.seriesPage ? seriesBanner : null
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem) root.openBook(currentItem.bookId)
        Keys.onMenuPressed: if (currentItem) root.popupFor(currentItem, currentItem, true)
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Book covers")
    }
    Component {
        id: seriesBanner
        SeriesHeader {
            objectName: "seriesHeader"
            width: grid.width - 2 * grid.pad
            library: root.library
            source: root.nativeView           // already the series' books when the C++ view is there
            name: root.kindValue
            descending: root.sortDescending
            onStartRequested: id => root.openBook(id)
            onOrderToggled: root.sortBy(2)
            onMarkRequested: (ids, finished) => root.markSeries(root.kindValue, ids, finished)
        }
    }
    Component {
        id: gridDelegate
        Item {
            id: cell
            required property int index
            required property string bookId
            required property string title
            required property string author
            required property string series
            required property double durationSec
            required property url coverUrl
            required property double progress
            required property bool isFinished
            required property bool hasEbook
            required property bool hasAudio
            required property double ebookProgress
            readonly property bool current: GridView.isCurrentItem
            readonly property string dl: root.dlStateOfItem(bookId)
            readonly property bool needsServer: root.offline && dl !== "done"
            readonly property bool playing: root.playingId === bookId
            opacity: needsServer ? 0.6 : 1
            width: grid.cellWidth
            height: grid.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                             .arg(root.status(progress, isFinished, durationSec, ebookProgress, hasEbook)) + ", " + root.formatName(hasAudio, hasEbook) + (dl === "done" ? qsTr(", downloaded") : "") + (needsServer ? qsTr(", not downloaded, needs the server") : "")
            Accessible.selected: current
            Accessible.onPressAction: root.openBook(bookId)

            Rectangle {
                anchors.fill: parent; anchors.margins: 3
                radius: 6
                color: hover.hovered && !cell.current ? Theme.hover : "transparent"
            }
            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 6
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: width
                    CoverImage {
                        anchors.fill: parent
                        title: cell.title; author: cell.author; source: cell.coverUrl
                        radius: 4
                    }
                    // progress line on the cover's bottom edge
                    Rectangle {
                        visible: cell.progress > 0 && !cell.isFinished
                        x: 6; y: parent.height - 9
                        width: parent.width - 12; height: 3; radius: 1.5
                        color: Qt.alpha("black", 0.45)
                        Rectangle { width: parent.width * cell.progress; height: parent.height; radius: 1.5; color: Theme.highlight }
                    }
                    // format badge: headphones, book, or both
                    Rectangle {
                        x: parent.width - width - 6; y: 6
                        width: badge.width + 10; height: 22; radius: 11
                        color: Qt.alpha("black", 0.6)
                        FormatGlyphs {
                            id: badge
                            anchors.centerIn: parent
                            audio: cell.hasAudio; ebook: cell.hasEbook
                            glyphColor: "white"
                            Accessible.role: Accessible.StaticText
                            Accessible.name: root.formatName(cell.hasAudio, cell.hasEbook)
                        }
                    }
                    // finished badge: a check in a disc on the cover's bottom-left corner
                    Rectangle {
                        objectName: "finishedBadge"
                        visible: cell.isFinished
                        x: 6; y: parent.height - height - 6
                        width: 22; height: 22; radius: 11
                        color: Theme.highlight
                        Glyph { anchors.centerIn: parent; width: 13; height: 13; name: "check"; stroke: 2.6; color: Theme.highlightedText; Accessible.ignored: true }
                        Accessible.ignored: true      // the tile's own name already says "Finished"
                    }
                    // "..." on hover or focus: the visible way to the right-click menu
                    GlyphButton {
                        objectName: "tileMore"
                        visible: opacity > 0
                        opacity: hover.hovered || cell.current || activeFocus ? 1 : 0
                        x: 4; y: 4
                        width: 30; height: 30; glyphSize: 18
                        glyph: "more"
                        tip: qsTr("More actions for %1").arg(Fmt.cleanTitle(cell.title))
                        background: Rectangle { radius: 15; color: Qt.alpha("black", 0.6) }
                        palette.buttonText: "white"
                        onClicked: { grid.currentIndex = cell.index; root.popupFor(cell, cell) }
                    }
                    // selection ring
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -3
                        radius: 7; color: "transparent"
                        border.width: cell.current ? 3 : 0
                        border.color: grid.activeFocus ? Theme.highlight : Theme.secondaryText
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.topMargin: 2
                    text: Fmt.cleanTitle(cell.title)
                    maximumLineCount: 2
                    wrapMode: Text.Wrap
                    elide: Text.ElideRight
                    lineHeight: 1.0
                    font.weight: Font.DemiBold
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    text: Fmt.authors(cell.author).join(", ")
                    elide: Text.ElideRight
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: (cell.playing ? qsTr("Now playing") : root.status(cell.progress, cell.isFinished, cell.durationSec, cell.ebookProgress, cell.hasEbook)) + (cell.needsServer ? " · " + qsTr("Needs the server") : "")
                        elide: Text.ElideRight
                        color: cell.playing ? Theme.highlight : Theme.secondaryText
                        font.pointSize: Theme.smallPt * 0.95
                    }
                    Glyph {
                        visible: cell.dl === "done"
                        Layout.preferredWidth: 13; Layout.preferredHeight: 13
                        name: "download"; stroke: 2.2; color: Theme.secondaryText
                        Accessible.name: qsTr("Downloaded")
                    }
                }
                Item { Layout.fillHeight: true }
            }
            HoverHandler { id: hover }
            // a click only selects; say how to open (R3U-31)
            ToolTip.visible: hover.hovered && !grid.moving; ToolTip.delay: 1200; ToolTip.timeout: 4000
            ToolTip.text: qsTr("Double-click to open. Right-click for more.")
            TapHandler {
                onTapped: { grid.currentIndex = cell.index; grid.forceActiveFocus() }
                onDoubleTapped: root.openBook(cell.bookId)
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: { grid.currentIndex = cell.index; grid.forceActiveFocus(); root.popupFor(cell, cell) }
            }
            // touch screens have no right click: a long press opens the same menu
            TapHandler {
                objectName: "tileLongPress"
                acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
                onLongPressed: { grid.currentIndex = cell.index; grid.forceActiveFocus(); root.popupFor(cell, cell) }
            }
        }
    }

    // ---------------------------------------------------------------- list
    // Column header: a button when the model can sort by it, plain text otherwise.
    component HeaderCell: Item {
        id: hc
        property string text
        property int key: -1
        property bool rightAlign: false
        readonly property bool sortable: key >= 0 && root.sortKey >= 0
        readonly property bool active: sortable && root.sortKey === key
        implicitHeight: 28
        Accessible.role: sortable ? Accessible.Button : Accessible.StaticText
        Accessible.name: sortable ? qsTr("Sort by %1").arg(text) : text
        Accessible.onPressAction: if (sortable) root.sortBy(key)
        Row {
            anchors.verticalCenter: parent.verticalCenter
            anchors.right: hc.rightAlign ? parent.right : undefined
            spacing: 4
            layoutDirection: hc.rightAlign ? Qt.RightToLeft : Qt.LeftToRight
            Label {
                textFormat: Text.PlainText
                text: hc.text
                color: hc.active ? Theme.text : Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.weight: hc.active ? Font.DemiBold : Font.Normal
            }
            Glyph {
                visible: hc.active
                width: 10; height: 10; anchors.verticalCenter: parent.verticalCenter
                name: root.sortDescending ? "down" : "up"; stroke: 2.4; color: Theme.secondaryText
            }
        }
        TapHandler { enabled: hc.sortable; onTapped: root.sortBy(hc.key) }
        HoverHandler { enabled: hc.sortable; cursorShape: Qt.PointingHandCursor }
    }
    ListView {
        id: table
        visible: root.mode === "list" && listModel.shownCount > 0
        anchors.fill: parent
        clip: true
        model: listModel
        currentIndex: -1
        keyNavigationEnabled: true
        activeFocusOnTab: true
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onMenuPressed: if (currentItem) root.popupFor(currentItem, currentItem, true)
        headerPositioning: root.seriesPage ? ListView.InlineHeader : ListView.OverlayHeader
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem) root.openBook(currentItem.bookId)
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Book list")

        readonly property int pad: 16
        readonly property bool showNarrator: width >= 900
        readonly property bool showProgress: width >= 620
        readonly property int wDur: 112
        readonly property int wProg: 150
        readonly property int wAuthor: width < 620 ? 112 : Math.max(140, Math.min(220, width * 0.2))
        readonly property int wNarr: showNarrator ? Math.max(140, Math.min(200, width * 0.17)) : 0

        header: Column {
            width: table.width
            Item {
                visible: root.seriesPage
                width: parent.width; height: visible ? banner.height + 12 : 0
                SeriesHeader {
                    id: banner
                    objectName: "seriesHeaderList"
                    visible: root.seriesPage
                    x: table.pad; y: 6
                    width: table.width - 2 * table.pad
                    library: root.library
                    name: root.kindValue
                    descending: root.sortDescending
                    onStartRequested: id => root.openBook(id)
                    onOrderToggled: root.sortBy(2)
                    onMarkRequested: (ids, finished) => root.markSeries(root.kindValue, ids, finished)
                }
            }
            Rectangle {
                z: 2
                width: table.width; height: 28
                color: Theme.base
                RowLayout {
                    anchors.fill: parent
                    anchors.leftMargin: table.pad + 36 + 12
                    anchors.rightMargin: table.pad
                    spacing: 12
                    HeaderCell { Layout.fillWidth: true; text: qsTr("Title"); key: 0 }
                    HeaderCell { Layout.preferredWidth: table.wAuthor; text: qsTr("Author"); key: 1 }
                    HeaderCell { visible: table.showNarrator; Layout.preferredWidth: table.wNarr; text: qsTr("Narrator"); key: -1 }
                    HeaderCell { Layout.preferredWidth: table.wDur; text: qsTr("Duration"); key: 5; rightAlign: true }
                    HeaderCell { visible: table.showProgress; Layout.preferredWidth: table.wProg; text: qsTr("Progress"); key: 4 }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
            }
        }
    }
    Component {
        id: rowDelegate
        ItemDelegate {
            id: row
            required property int index
            required property string bookId
            required property string title
            required property string author
            required property string narrator
            required property string series
            required property double durationSec
            required property url coverUrl
            required property double progress
            required property bool isFinished
            required property bool hasEbook
            required property bool hasAudio
            required property double ebookProgress
            readonly property bool current: ListView.isCurrentItem
            readonly property bool playing: root.playingId === bookId
            readonly property string dl: root.dlStateOfItem(bookId)
            readonly property bool needsServer: root.offline && dl !== "done"
            opacity: needsServer ? 0.6 : 1
            width: table.width
            height: 52
            leftPadding: table.pad; rightPadding: table.pad
            topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                             .arg(root.status(progress, isFinished, durationSec, ebookProgress, hasEbook)) + ", " + root.formatName(hasAudio, hasEbook) + (dl === "done" ? qsTr(", downloaded") : "") + (needsServer ? qsTr(", not downloaded, needs the server") : "")
            onClicked: { table.currentIndex = index; table.forceActiveFocus() }
            onDoubleClicked: root.openBook(bookId)
            ToolTip.visible: hovered && !table.moving; ToolTip.delay: 1200; ToolTip.timeout: 4000
            ToolTip.text: qsTr("Double-click to open. Right-click for more.")
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: { table.currentIndex = row.index; table.forceActiveFocus(); root.popupFor(row, row) }
            }
            TapHandler {
                objectName: "rowLongPress"
                acceptedDevices: PointerDevice.TouchScreen | PointerDevice.Stylus
                onLongPressed: { table.currentIndex = row.index; table.forceActiveFocus(); root.popupFor(row, row) }
            }

            background: Rectangle {
                color: row.current ? (table.activeFocus ? Theme.highlight : Qt.alpha(Theme.highlight, 0.35))
                                   : (row.index % 2 ? Theme.alternateBase : Theme.base)
                Rectangle {
                    visible: row.hovered && !row.current
                    anchors.fill: parent; color: Theme.hover
                }
            }
            contentItem: RowLayout {
                spacing: 12
                readonly property color fg: row.current && table.activeFocus ? Theme.highlightedText : Theme.text
                readonly property color fg2: row.current && table.activeFocus ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                CoverImage {
                    Layout.preferredWidth: 36; Layout.preferredHeight: 36
                    title: row.title; author: row.author; source: row.coverUrl
                    radius: 2
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 0
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: Fmt.cleanTitle(row.title)
                        elide: Text.ElideRight
                        color: parent.parent.fg
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.playing ? qsTr("Now playing")
                            : table.showProgress ? row.series
                            : [row.series, row.isFinished ? qsTr("Finished") : row.progress > 0 ? Math.round(row.progress * 100) + "%" : ""]
                                .filter(function (t) { return t.length }).join(" · ")
                        elide: Text.ElideRight
                        color: row.playing ? (row.current && table.activeFocus ? Theme.highlightedText : Theme.highlight) : parent.parent.fg2
                        font.pointSize: Theme.smallPt
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.preferredWidth: table.wAuthor
                    text: Fmt.authors(row.author).join(", ")
                    elide: Text.ElideRight
                    color: parent.fg2
                }
                Label {
                    textFormat: Text.PlainText
                    visible: table.showNarrator
                    Layout.preferredWidth: table.wNarr
                    text: row.narrator
                    elide: Text.ElideRight
                    color: parent.fg2
                }
                RowLayout {
                    Layout.preferredWidth: table.wDur
                    Layout.fillWidth: false
                    spacing: 5
                    FormatGlyphs {
                        audio: row.hasAudio; ebook: row.hasEbook
                        size: 13
                        glyphColor: parent.parent.fg2
                        Accessible.role: Accessible.StaticText
                        Accessible.name: root.formatName(row.hasAudio, row.hasEbook)
                    }
                    Glyph {
                        visible: row.dl === "done"
                        Layout.preferredWidth: 13; Layout.preferredHeight: 13
                        name: "download"; stroke: 2.2; color: parent.parent.fg2
                        Accessible.name: qsTr("Downloaded")
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        text: row.durationSec > 0 ? Fmt.duration(row.durationSec) : qsTr("Ebook")
                        horizontalAlignment: Text.AlignRight
                        color: parent.parent.fg2
                        font.features: { "tnum": 1 }
                    }
                }
                Item {
                    visible: table.showProgress
                    Layout.preferredWidth: table.wProg
                    Layout.preferredHeight: 20
                    readonly property bool dual: row.hasAudio && row.hasEbook && !row.isFinished && (row.progress > 0 || row.ebookProgress > 0)
                    Label { textFormat: Text.PlainText;      // both formats: "Listened 40% · Read 12%"
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        visible: parent.dual
                        text: root.status(row.progress, row.isFinished, row.durationSec, row.ebookProgress, row.hasEbook) + (row.needsServer ? " · " + qsTr("Needs the server") : "")
                        elide: Text.ElideRight
                        color: row.current && table.activeFocus ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                        font.pointSize: Theme.smallPt
                    }
                    Label {
                        textFormat: Text.PlainText
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !parent.dual && (row.isFinished || row.progress <= 0)
                        text: row.isFinished ? qsTr("Finished") : qsTr("Not started")
                        color: row.current && table.activeFocus ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                        font.pointSize: Theme.smallPt
                    }
                    RowLayout {
                        anchors.fill: parent
                        visible: !parent.dual && !row.isFinished && row.progress > 0
                        spacing: 8
                        ThinProgress {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            value: row.progress
                        }
                        Label {
                            textFormat: Text.PlainText
                            text: Math.round(row.progress * 100) + "%"
                            color: parent.parent.parent.fg2
                            font.pointSize: Theme.smallPt
                            font.features: { "tnum": 1 }
                            Layout.preferredWidth: 32
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
                GlyphButton {
                    objectName: "rowMore"
                    Layout.preferredWidth: 28; Layout.preferredHeight: 28
                    opacity: row.hovered || row.current || activeFocus ? 1 : 0
                    enabled: opacity > 0
                    glyph: "more"; glyphSize: 16
                    tip: qsTr("More actions for %1").arg(Fmt.cleanTitle(row.title))
                    palette.buttonText: parent.fg2
                    onClicked: { table.currentIndex = row.index; root.popupFor(row, row) }
                }
            }
        }
    }

    // ---------------------------------------------------------------- empty
    EmptyState {
        objectName: "libraryEmpty"
        anchors.fill: parent
        visible: (root.mode === "grid" ? gridModel.shownCount : listModel.shownCount) === 0
        Accessible.role: Accessible.StaticText
        Accessible.name: heading + ". " + body
        heading: root.loadFailed ? qsTr("Can\u2019t load your library")
               : root.loadingFirst ? qsTr("Loading your library")
               : root.query.length ? qsTr("No results for \u201c%1\u201d").arg(root.query)
               : root.kind === "continue" ? qsTr("Nothing in progress")
               : qsTr("No books here")
        body: root.loadFailed ? root.loadError
            : root.loadingFirst ? qsTr("This takes a moment the first time.")
            : root.query.length ? qsTr("Check the spelling, or search by author, narrator or series.")
            : root.kind === "continue" ? qsTr("Books you start listening to appear here, so you can pick up where you left off.")
            : qsTr("Books added to your server library will show up here.")
        actionText: root.loadFailed && !!root.library && typeof root.library.refresh === "function" ? qsTr("Try again") : ""
        onAction: root.library.refresh()
    }
}
