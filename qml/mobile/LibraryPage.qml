// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "../components"
import "../components/Fmt.js" as Fmt

// Library tab: Books (grid or list), Series and Authors, with search, filter chips and a sort sheet.
// Data is the shared `library` model (abp::LibraryModel roles: bookId title author narrator series
// durationSec coverUrl progress isFinished addedAt hasAudio hasEbook ebookProgress ...), already one entry
// per title with audio and ebook merged. Opened as a tab root, or pushed by win.openGroup(kind, name) with
// filterKind "series" | "author" set (series then show in volume order).
Item {
    id: root
    required property QtObject library
    required property QtObject player
    required property QtObject session
    required property QtObject downloads
    required property QtObject reader
    required property var win

    property string filterKind: ""         // "" | "author" | "series"
    property string filterValue: ""
    property string section: "books"       // "books" | "series" | "authors"
    property string viewMode: "grid"       // "grid" | "list"
    property string statusFilter: "all"    // all | progress | notstarted | finished | downloaded
    property string query: ""
    // `query` is what the box holds; the lists filter by appliedQuery, a moment later (one walk of the library per pause, not per key).
    property string appliedQuery: ""
    property int queryDelay: 180
    onQueryChanged: { if (queryDelay <= 0 || query === "") { queryTimer.stop(); appliedQuery = query } else queryTimer.restart() }
    Timer { id: queryTimer; interval: root.queryDelay; onTriggered: root.appliedQuery = root.query }
    property bool searchOpen: false

    readonly property bool filtered: filterKind.length > 0
    readonly property bool offline: Fmt.libraryOffline(library)      // books that are not downloaded cannot play: they are dimmed and say so
    // pull down to sync (docs/sync.md): the whole library, so on the tab root only, not inside a series or author
    readonly property bool syncing: !!win && !!win.sync && win.syncing
    readonly property bool canPull: !!win && !!win.sync && !filtered
    function pullRefresh() { if (canPull) win.syncNow() }
    readonly property string sizeClass: width < 600 ? "compact" : width < 840 ? "medium" : "expanded"
    readonly property int gutter: 16
    readonly property int shownCount: viewMode === "grid" ? gridModel.shownCount : listModel.shownCount
    readonly property int totalCount: library && library.count !== undefined ? library.count : 0
    property bool canSort: false           // the model can sort (the real one and the mock can)
    onLibraryChanged: canSort = !!library && ("sortKey" in library)
    readonly property int sortKey: kit.prefs.sortKey
    readonly property bool sortDescending: kit.prefs.sortDescending
    readonly property var sortNames: [qsTr("Title"), qsTr("Author"), qsTr("Series"), qsTr("Date Added"), qsTr("Progress"), qsTr("Duration")]
    readonly property bool loading: !!library && library.loading === true
    readonly property string loadError: library && typeof library.error === "string" ? library.error : ""
    readonly property alias kit: bookKit
    readonly property alias searchField: searchInput
    readonly property alias grid: gridView
    readonly property alias list: listView
    readonly property alias groups: groupLists

    BookKit { id: bookKit; library: root.library; player: root.player; downloads: root.downloads; reader: root.reader; win: root.win }
    FontMetrics { id: fm; font.pointSize: Theme.basePt }       // the grid cell is sized from the scaled font (R3U-20a)

    // ------------------------------------------------------------ actions
    function setSort(key, descending) {
        kit.prefs.sortKey = key; kit.prefs.sortDescending = descending
        applySort()
    }
    function applySort() {
        if (!canSort) return
        library.sortKey = sortKey
        library.sortDescending = sortDescending
    }
    function focusSearch() { searchOpen = true; searchInput.forceActiveFocus() }
    function closeSearch() { searchInput.text = ""; searchOpen = false; searchInput.focus = false }
    function scrollToTop() {
        if (section !== "books") return
        (viewMode === "grid" ? gridView : listView).positionViewAtBeginning()
    }
    function rowOf(id) {
        var n = gridModel.items.count
        for (var i = 0; i < n; ++i) { var m = gridModel.items.get(i).model; if (m.bookId === id) return m }
        return null
    }
    function openBookSheet(id) {
        var m = rowOf(id)
        if (!m || !win) return
        win.openSheet(bookSheetC, { win: win, library: library, player: player, downloads: downloads, reader: reader,
                                    bookId: id, title: m.title, author: m.author, series: m.series })
    }
    function openSortSheet() {
        if (!win) return
        win.openSheet(sortSheetC, { win: win, sortKey: sortKey, sortDescending: sortDescending,
                                    apply: function (k, d) { root.setSort(k, d) } })
    }
    function openLibrarySheet() {
        if (!win) return
        win.openSheet(librarySheetC, { win: win, libraries: session.libraries, currentId: session.currentLibraryId,
                                       apply: function (id) { root.session.selectLibrary(id) } })
    }
    function back() {
        if (searchOpen) closeSearch()
        else if (StackView.view && StackView.view.depth > 1) StackView.view.pop()
    }
    function clearFilters() { statusFilter = "all"; closeSearch() }

    Component { id: bookSheetC; BookSheet {} }
    Component { id: sortSheetC; SortSheet {} }
    Component { id: librarySheetC; LibrarySheet {} }

    // A series page lists its volumes in order: the model sorts by series (then volume) while it is open.
    // The model's order is shared by every library page. The tab root applies the saved sort; a series page
    // sorts by series (volume order) while it is open and puts the previous order back when it closes.
    property var _savedSort: null
    property bool seriesDescending: false                 // the series banner's order switch (latest volume first)
    // what the series banner's Start / Continue does: the same as tapping a tile (full player, nothing autoplays)
    function startSeriesBook(id) {
        if (!win) return
        if (typeof win.openBookPlayer === "function") win.openBookPlayer(id)
        else win.openBook(id)
    }
    function toggleSeriesOrder() {
        seriesDescending = !seriesDescending
        if (canSort) library.sortDescending = seriesDescending
    }
    function updateSortOverride() {
        if (!canSort) return
        if (filterKind === "series") {
            if (!_savedSort) _savedSort = { key: library.sortKey, desc: library.sortDescending }
            seriesDescending = false
            library.sortKey = 2; library.sortDescending = false
        } else if (_savedSort) {
            library.sortKey = _savedSort.key; library.sortDescending = _savedSort.desc; _savedSort = null
        }
    }
    Component.onCompleted: { canSort = !!library && ("sortKey" in library); if (!filtered) applySort(); updateSortOverride() }
    Component.onDestruction: if (_savedSort && canSort) { library.sortKey = _savedSort.key; library.sortDescending = _savedSort.desc }
    onFilterKindChanged: { updateSortOverride(); refreshAll() }
    onFilterValueChanged: refreshAll()

    // libraries (switcher shown with two or more)
    readonly property int libraryCount: libs.items.count
    readonly property string libraryName: {
        var n = libs.items.count
        for (var i = 0; i < n; ++i) {
            var m = libs.items.get(i).model
            if (m.id === (session ? session.currentLibraryId : "")) return m.name
        }
        return ""
    }
    DelegateModel {
        id: libs
        model: root.session && root.session.libraries !== undefined ? root.session.libraries : null
        delegate: Item {}
    }
    readonly property string title: filtered ? filterValue
        : section === "series" ? qsTr("Series") : section === "authors" ? qsTr("Authors")
        : (libraryCount > 1 && libraryName.length ? libraryName : qsTr("Library"))

    // ------------------------------------------------------------ filtering
    function started(m) { return m.progress > 0 || m.ebookProgress > 0 }
    function matches(m) {
        if (filterKind === "author" && Fmt.authors(m.author).indexOf(filterValue) < 0) return false
        if (filterKind === "series" && Fmt.seriesName(m.series) !== filterValue) return false
        switch (statusFilter) {
        case "progress": if (!(started(m) && !m.isFinished)) return false; break
        case "notstarted": if (started(m) || m.isFinished) return false; break
        case "finished": if (!m.isFinished) return false; break
        case "unfinished": if (m.isFinished) return false; break
        case "downloaded": if (kit.dlStateOfItem(m.bookId) !== "done") return false; break
        }
        var words = appliedQuery.toLowerCase().split(/\s+/)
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
    function refreshAll() { gridModel.refresh(); listModel.refresh() }
    onAppliedQueryChanged: refreshAll()
    onStatusFilterChanged: refreshAll()
    Connections {
        target: root.downloads
        ignoreUnknownSignals: true
        function onRevisionChanged() { if (root.statusFilter === "downloaded") root.refreshAll() }
    }
    // With the real model the search, the author/series page and the status chips run in C++ (abp::LibraryViewModel, one per page, so a
    // series page over the library does not disturb it); only "downloaded" needs the download state, which stays the JavaScript
    // predicate, run over the rows the C++ view lets through. The mock has no createView and keeps the JavaScript filter (R3U-11).
    readonly property QtObject nativeView: library && typeof library.createView === "function" ? library.createView() : null
    Binding { target: root.nativeView; property: "query"; value: root.appliedQuery; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    Binding { target: root.nativeView; property: "kind"; value: root.filterKind.length ? root.filterKind : "all"; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    Binding { target: root.nativeView; property: "kindValue"; value: root.filterValue; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    Binding { target: root.nativeView; property: "status"; value: root.statusFilter === "downloaded" ? "all" : root.statusFilter; when: root.nativeView !== null; restoreMode: Binding.RestoreNone }
    readonly property bool passAll: nativeView !== null && statusFilter !== "downloaded"
    readonly property QtObject viewModel: nativeView ? nativeView : library
    FilteredModel { id: gridModel; active: root.viewMode === "grid"; passAll: root.passAll; model: root.viewModel; predicate: root.matches; delegate: gridDelegate }
    FilteredModel { id: listModel; active: root.viewMode === "list"; passAll: root.passAll; model: root.viewModel; predicate: root.matches; delegate: rowDelegate }

    // ------------------------------------------------------------ small parts
    component TopButton: GlyphButton {
        implicitWidth: 48; implicitHeight: 48
        glyphSize: 22
    }
    component Chip: Item {
        id: chip
        property string label
        property bool checked: false
        signal clicked()
        implicitWidth: chipLabel.implicitWidth + 28
        implicitHeight: 48
        Accessible.role: Accessible.RadioButton
        Accessible.name: label
        Accessible.checked: checked
        Accessible.onPressAction: clicked()
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width; height: 34; radius: 17
            color: chip.checked ? Theme.highlight : "transparent"
            border.width: chip.checked ? 0 : 1
            border.color: Theme.separator
            Label {
                textFormat: Text.PlainText
                id: chipLabel
                anchors.centerIn: parent
                text: chip.label
                color: chip.checked ? Theme.highlightedText : Theme.text
                font.pointSize: Theme.smallPt
            }
        }
        TapHandler { onTapped: chip.clicked() }
    }
    component FormatGlyphs: Row {
        property bool audio: true
        property bool ebook: false
        property color glyphColor: Theme.secondaryText
        property int size: 14
        spacing: 3
        Glyph { visible: parent.audio; width: parent.size; height: parent.size; name: "headphones"; stroke: 2; color: parent.glyphColor }
        Glyph { visible: parent.ebook; width: parent.size; height: parent.size; name: "ebook"; stroke: 2; color: parent.glyphColor }
    }

    // ------------------------------------------------------------ layout
    Rectangle { anchors.fill: parent; color: Theme.base }
    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // top bar, 56 dp
        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: 56 + Theme.contentTop
            Accessible.role: Accessible.ToolBar
            Accessible.name: qsTr("Library toolbar")
            RowLayout {
                anchors.fill: parent
                anchors.topMargin: Theme.contentTop
                anchors.leftMargin: root.gutter - 8; anchors.rightMargin: root.gutter - 8
                spacing: 0
                TopButton {
                    visible: root.filtered || root.searchOpen
                    glyph: "down"; rotation: 90
                    tip: root.searchOpen ? qsTr("Close search") : qsTr("Back")
                    onClicked: root.back()
                }
                // title, a drop-down when there is more than one library
                Item {
                    visible: !root.searchOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    Layout.leftMargin: root.filtered ? 0 : 8
                    readonly property bool switcher: !root.filtered && root.section === "books" && root.libraryCount > 1
                    Accessible.role: parent.switcher ? Accessible.Button : Accessible.Heading
                    Accessible.name: switcher ? qsTr("%1, switch library").arg(root.title) : root.title
                    Accessible.onPressAction: if (switcher) root.openLibrarySheet()
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width
                        spacing: 6
                        Label {
                            textFormat: Text.PlainText
                            id: titleLabel
                            text: root.title
                            font.pointSize: Theme.basePt * 1.3
                            font.weight: Font.DemiBold
                            elide: Text.ElideRight
                            width: Math.min(implicitWidth, parent.width - (parent.parent.switcher ? 24 : 0))
                        }
                        Glyph {
                            visible: parent.parent.switcher
                            anchors.verticalCenter: parent.verticalCenter
                            width: 14; height: 14; name: "down"; stroke: 2.2; color: Theme.secondaryText
                        }
                    }
                    TapHandler { enabled: parent.switcher; onTapped: root.openLibrarySheet() }
                }
                TextField {
                    id: searchInput
                    visible: root.searchOpen
                    Layout.fillWidth: true
                    Layout.preferredHeight: 44
                    placeholderText: qsTr("Search, or format:ebook")
                    inputMethodHints: Qt.ImhNoPredictiveText
                    EnterKey.type: Qt.EnterKeySearch
                    Accessible.name: qsTr("Search library")
                    Accessible.role: Accessible.EditableText
                    onTextChanged: root.query = text
                    onAccepted: focus = false
                }
                TopButton {
                    visible: root.searchOpen && searchInput.text.length > 0
                    glyph: "close"; tip: qsTr("Clear search")
                    onClicked: { searchInput.text = ""; searchInput.forceActiveFocus() }
                }
                TopButton {
                    objectName: "searchButton"
                    visible: !root.searchOpen
                    glyph: "search"; tip: qsTr("Search")
                    onClicked: root.focusSearch()
                }
                TopButton {
                    objectName: "sortButton"
                    visible: !root.searchOpen && root.section === "books" && root.canSort
                    glyph: "sort"
                    tip: qsTr("Sort by %1, %2").arg(root.sortNames[root.sortKey])
                         .arg(root.sortDescending ? qsTr("descending") : qsTr("ascending"))
                    onClicked: root.openSortSheet()
                }
                TopButton {
                    objectName: "viewButton"
                    visible: !root.searchOpen && root.section === "books"
                    glyph: root.viewMode === "grid" ? "list" : "grid"
                    tip: root.viewMode === "grid" ? qsTr("Show as list") : qsTr("Show as grid")
                    onClicked: root.viewMode = root.viewMode === "grid" ? "list" : "grid"
                }
            }
        }

        // Books / Series / Authors
        Item {
            visible: !root.filtered
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            Layout.leftMargin: root.gutter; Layout.rightMargin: root.gutter
            Accessible.role: Accessible.Grouping
            Accessible.name: qsTr("Browse by")
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 40; radius: 20
                color: Theme.hover
                Row {
                    anchors.fill: parent
                    anchors.margins: 3
                    Repeater {
                        model: [{ key: "books", label: qsTr("Books") }, { key: "series", label: qsTr("Series") }, { key: "authors", label: qsTr("Authors") }]
                        Item {
                            id: seg
                            required property var modelData
                            readonly property bool on: root.section === modelData.key
                            width: parent.width / 3; height: parent.height
                            objectName: "section-" + modelData.key
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.label
                            Accessible.checked: on
                            Accessible.onPressAction: root.section = modelData.key
                            Rectangle {
                                anchors.fill: parent; radius: height / 2
                                color: seg.on ? Theme.highlight : "transparent"
                                Label {
                                    textFormat: Text.PlainText
                                    anchors.centerIn: parent
                                    text: seg.modelData.label
                                    color: seg.on ? Theme.highlightedText : Theme.text
                                    font.weight: seg.on ? Font.DemiBold : Font.Normal
                                }
                            }
                            TapHandler { onTapped: root.section = seg.modelData.key }
                        }
                    }
                }
            }
        }

        // filter chips
        Flickable {
            id: chipRow
            visible: root.section === "books"
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            contentWidth: chips.width + 2 * root.gutter
            contentHeight: 48
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick
            function reveal(cx, cw) {
                const right = cx + cw + 2 * root.gutter
                if (cx < contentX) contentX = Math.max(0, cx)
                else if (right > contentX + width) contentX = Math.max(0, Math.min(contentWidth - width, right - width))
            }
            Row {
                id: chips
                x: root.gutter
                spacing: 8
                Repeater {
                    model: [{ key: "all", label: qsTr("All") }, { key: "progress", label: qsTr("In progress") },
                            { key: "notstarted", label: qsTr("Not started") }, { key: "finished", label: qsTr("Finished") },
                            { key: "unfinished", label: qsTr("Not finished") },
                            { key: "downloaded", label: qsTr("Downloaded") }]
                    Chip {
                        required property var modelData
                        objectName: "chip-" + modelData.key
                        label: modelData.label
                        checked: root.statusFilter === modelData.key
                        onClicked: root.statusFilter = modelData.key
                        // a selected chip that sits (partly) outside the strip scrolls into view
                        onCheckedChanged: if (checked) chipRow.reveal(x, width)
                        Component.onCompleted: if (checked) Qt.callLater(chipRow.reveal, x, width)
                    }
                }
            }
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            // ---------------------------------------------------- grid
            GridView {
                id: gridView
                visible: root.section === "books" && root.viewMode === "grid" && gridModel.shownCount > 0
                anchors.fill: parent
                readonly property int pad: root.gutter
                readonly property int cols: root.sizeClass === "compact" ? 3 : Math.max(4, Math.floor((width - 2 * pad) / 150))
                readonly property int coverSize: cellWidth - 8
                leftMargin: pad; rightMargin: pad; topMargin: 4; bottomMargin: 12
                cellWidth: Math.floor((width - 2 * pad) / cols)
                cellHeight: coverSize + 10 + Math.ceil(fm.height * 2.5) + Math.ceil(fm.height * 1.1) + 12
                clip: true
                model: gridModel
                reuseItems: true
                header: root.filterKind === "series" ? seriesBanner : null
                boundsBehavior: Flickable.DragOverBounds
                // The series banner settles after the view has positioned itself (its summary fills in once the model has
                // rows), and a view keeps contentY when its header grows: the banner's top ended up above the viewport,
                // its title clipped. Keep the beginning in view until the user scrolls.
                property bool pinTop: true
                onMovementStarted: pinTop = false
                Connections {
                    target: gridView.headerItem
                    ignoreUnknownSignals: true
                    function onHeightChanged() { if (gridView.pinTop) gridView.positionViewAtBeginning() }
                }
                ScrollBar.vertical: ScrollBar {}
                PullRefresh { flick: gridView; busy: root.syncing; active: root.canPull; onRequested: root.pullRefresh() }
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Book covers")
            }
            Component {
                id: seriesBanner
                SeriesHeader {
                    objectName: "seriesHeader"
                    compact: true
                    width: gridView.width - 2 * gridView.pad
                    library: root.library; source: root.nativeView; name: root.filterValue; descending: root.seriesDescending
                    onStartRequested: id => root.startSeriesBook(id)
                    onOrderToggled: root.toggleSeriesOrder()
                    onMarkRequested: (ids, finished) => root.win.markSeries(root.filterValue, ids, finished)
                }
            }
            Component {
                id: seriesBannerList
                Item {
                    width: listView.width; height: banner.height + 12
                    SeriesHeader {
                        id: banner
                        objectName: "seriesHeaderList"
                        compact: true
                        x: root.gutter; y: 4
                        width: parent.width - 2 * root.gutter
                        library: root.library; source: root.nativeView; name: root.filterValue; descending: root.seriesDescending
                        onStartRequested: id => root.startSeriesBook(id)
                        onOrderToggled: root.toggleSeriesOrder()
                        onMarkRequested: (ids, finished) => root.win.markSeries(root.filterValue, ids, finished)
                    }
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
                    readonly property string dl: kit.dlStateOfItem(bookId)
                    readonly property bool needsServer: root.offline && dl !== "done"
                    opacity: needsServer ? 0.6 : 1
                    width: gridView.cellWidth
                    height: gridView.cellHeight
                    Accessible.role: Accessible.ListItem
                    Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                                     .arg(kit.status(progress, isFinished, durationSec, ebookProgress, hasEbook)) + ", " + kit.formatName(hasAudio, hasEbook)
                                     + (dl === "done" ? qsTr(", downloaded") : "") + (needsServer ? qsTr(", not downloaded, needs the server") : "")
                    Accessible.onPressAction: root.win.openBook(bookId)
                    ColumnLayout {
                        anchors.fill: parent
                        anchors.margins: 4
                        spacing: 4
                        Item {
                            Layout.preferredWidth: gridView.coverSize
                            Layout.preferredHeight: gridView.coverSize
                            CoverImage {
                                anchors.fill: parent
                                title: cell.title; author: cell.author; source: cell.coverUrl
                                radius: 6
                            }
                            Rectangle {
                                visible: (cell.progress > 0 || cell.ebookProgress > 0) && !cell.isFinished
                                x: 6; y: parent.height - 9
                                width: parent.width - 12; height: 3; radius: 1.5
                                color: Qt.alpha("black", 0.45)
                                Rectangle {
                                    width: parent.width * Math.max(cell.progress, cell.durationSec > 0 ? 0 : cell.ebookProgress)
                                    height: parent.height; radius: 1.5; color: Theme.highlight
                                }
                            }
                            Rectangle {
                                x: parent.width - width - 5; y: 5
                                width: badge.width + 10; height: 20; radius: 10
                                color: Qt.alpha("black", 0.6)
                                FormatGlyphs {
                                    id: badge
                                    anchors.centerIn: parent
                                    audio: cell.hasAudio; ebook: cell.hasEbook
                                    size: 12
                                    glyphColor: "white"
                                    Accessible.ignored: true
                                }
                            }
                            Rectangle {
                                objectName: "finishedBadge"
                                visible: cell.isFinished
                                x: 5; y: parent.height - height - 5; width: 22; height: 22; radius: 11
                                color: Theme.highlight
                                Glyph { anchors.centerIn: parent; width: 13; height: 13; name: "check"; stroke: 2.6; color: Theme.highlightedText; Accessible.ignored: true }
                                Accessible.ignored: true      // the tile's own name already says "Finished"
                            }
                            Rectangle {
                                visible: cell.dl === "done"
                                x: 5; y: 5; width: 20; height: 20; radius: 10
                                color: Qt.alpha("black", 0.6)
                                Glyph { anchors.centerIn: parent; width: 12; height: 12; name: "download"; stroke: 2.2; color: "white" }
                            }
                        }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            text: Fmt.cleanTitle(cell.title)
                            wrapMode: Text.Wrap
                            maximumLineCount: 2
                            lineHeight: 0.95
                            elide: Text.ElideRight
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
                        Item { Layout.fillHeight: true }
                    }
                    TapHandler {
                        onTapped: root.win.openBook(cell.bookId)
                        onLongPressed: root.openBookSheet(cell.bookId)
                    }
                    // Screen readers have no long press: this element opens the same sheet (no touch handling of its own)
                    Item {
                        objectName: "tileMore"
                        x: 0; y: 0; width: 48; height: 48
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("More actions for %1").arg(Fmt.cleanTitle(cell.title))
                        Accessible.onPressAction: root.openBookSheet(cell.bookId)
                    }
                }
            }

            // ---------------------------------------------------- list
            ListView {
                id: listView
                visible: root.section === "books" && root.viewMode === "list" && listModel.shownCount > 0
                anchors.fill: parent
                clip: true
                model: listModel
                bottomMargin: 8
                header: root.filterKind === "series" ? seriesBannerList : null
                boundsBehavior: Flickable.DragOverBounds
                property bool pinTop: true      // see gridView
                onMovementStarted: pinTop = false
                Connections {
                    target: listView.headerItem
                    ignoreUnknownSignals: true
                    function onHeightChanged() { if (listView.pinTop) listView.positionViewAtBeginning() }
                }
                ScrollBar.vertical: ScrollBar {}
                PullRefresh { flick: listView; busy: root.syncing; active: root.canPull; onRequested: root.pullRefresh() }
                Accessible.role: Accessible.List
                Accessible.name: qsTr("Book list")
            }
            Component {
                id: rowDelegate
                ItemDelegate {
                    id: row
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
                    readonly property bool playing: root.player && root.player.hasBook && root.player.bookId === bookId
                    readonly property string dl: kit.dlStateOfItem(bookId)
                    readonly property bool needsServer: root.offline && dl !== "done"
                    opacity: needsServer ? 0.6 : 1
                    width: listView.width
                    height: Math.max(72, implicitContentHeight + 16)      // follows the system font size (R3U-20a)
                    leftPadding: root.gutter; rightPadding: 4; topPadding: 0; bottomPadding: 0
                    Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                                     .arg(kit.status(progress, isFinished, durationSec, ebookProgress, hasEbook)) + ", " + kit.formatName(hasAudio, hasEbook)
                                     + (dl === "done" ? qsTr(", downloaded") : "") + (needsServer ? qsTr(", not downloaded, needs the server") : "")
                    onClicked: root.win.openBook(bookId)
                    onPressAndHold: root.openBookSheet(bookId)
                    background: Rectangle {
                        color: row.pressed ? Theme.hover : "transparent"
                        Rectangle { anchors.bottom: parent.bottom; x: root.gutter + 56 + 12; width: parent.width - x - root.gutter; height: 1; color: Theme.separator }
                    }
                    contentItem: RowLayout {
                        spacing: 12
                        CoverImage {
                            Layout.preferredWidth: 56; Layout.preferredHeight: 56
                            title: row.title; author: row.author; source: row.coverUrl
                            radius: 4
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 1
                            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: Fmt.cleanTitle(row.title); elide: Text.ElideRight; font.weight: Font.DemiBold }
                            Label {
                                textFormat: Text.PlainText
                                Layout.fillWidth: true
                                text: Fmt.authors(row.author).join(", ")
                                elide: Text.ElideRight; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                            }
                            RowLayout {
                                Layout.fillWidth: true
                                spacing: 6
                                FormatGlyphs {
                                    audio: row.hasAudio; ebook: row.hasEbook; size: 13
                                    Accessible.ignored: true
                                }
                                Glyph {
                                    visible: row.dl === "done"
                                    Layout.preferredWidth: 13; Layout.preferredHeight: 13
                                    name: "download"; stroke: 2.2; color: Theme.secondaryText
                                    Accessible.name: qsTr("Downloaded")
                                }
                                Label {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: (row.playing ? qsTr("Now playing") : kit.status(row.progress, row.isFinished, row.durationSec, row.ebookProgress, row.hasEbook)) + (row.needsServer ? " · " + qsTr("Needs the server") : "")
                                    elide: Text.ElideRight
                                    color: row.playing ? Theme.highlight : Theme.secondaryText
                                    font.pointSize: Theme.smallPt
                                }
                            }
                        }
                        MoreButton {
                            objectName: "rowMore"
                            tip: qsTr("More actions for %1").arg(Fmt.cleanTitle(row.title))
                            onClicked: root.openBookSheet(row.bookId)
                        }
                    }
                }
            }

            // ---------------------------------------------------- series, authors
            Item {
                id: groupLists
                anchors.fill: parent
                visible: root.section !== "books"
                GroupList {
                    anchors.fill: parent
                    visible: root.section === "series"
                    library: root.library
                    kind: "series"
                    query: root.appliedQuery
                    onPicked: name => root.win.openGroup("series", name)
                }
                GroupList {
                    anchors.fill: parent
                    visible: root.section === "authors"
                    library: root.library
                    kind: "author"
                    query: root.appliedQuery
                    onPicked: name => root.win.openGroup("author", name)
                }
            }

            // ---------------------------------------------------- empty, loading, error
            EmptyState {
                objectName: "libraryEmpty"
                anchors.fill: parent
                visible: root.section === "books" && root.shownCount === 0
                heading: root.loadError.length && root.totalCount === 0 ? qsTr("Can’t load your library")
                       : root.loading && root.totalCount === 0 ? qsTr("Loading your library")
                       : root.query.length ? qsTr("No results for “%1”").arg(root.query)
                       : root.totalCount > 0 && root.statusFilter !== "all" ? qsTr("Nothing here")
                       : root.filtered ? qsTr("No books here")
                       : qsTr("No books yet")
                body: root.loadError.length && root.totalCount === 0 ? root.loadError
                    : root.loading && root.totalCount === 0 ? qsTr("This takes a moment the first time.")
                    : root.query.length ? qsTr("Check the spelling, or search by author, narrator or series.")
                    : root.totalCount > 0 && root.statusFilter === "progress" ? qsTr("Books you start listening to appear here.")
                    : root.totalCount > 0 && root.statusFilter === "downloaded" ? qsTr("Downloaded books are listed here, so you can open them without a connection.")
                    : root.totalCount > 0 && root.statusFilter !== "all" ? qsTr("No book matches this filter.")
                    : qsTr("Books added to your server library will show up here.")
                actionText: root.loadError.length && root.totalCount === 0 && typeof root.library.refresh === "function" ? qsTr("Try again")
                          : root.statusFilter !== "all" || root.query.length ? qsTr("Show all books") : ""
                onAction: { if (root.loadError.length && root.totalCount === 0) root.library.refresh(); else root.clearFilters() }
            }
        }
    }
}
