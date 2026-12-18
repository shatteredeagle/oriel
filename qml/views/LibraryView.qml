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
    readonly property int shownCount: mode === "grid" ? gridModel.shownCount : listModel.shownCount
    property string contentKind: "all"  // "all" | "ebooks" | "audio": only when the library holds both
    signal openBook(string bookId)
    signal readBook(string bookId)      // an audiobook that also has an ebook: read it without audio
    signal showFiltered(string kind, string value)
    signal sortBy(int key)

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
    function popupFor(item, row) {
        menu.ebookOnly = ebookOnlyBook(row.bookId)
        menu.hasEbook = hasEbookBook(row.bookId)
        menu.book = { bookId: row.bookId, title: row.title, author: row.author, series: row.series }
        menu.popup()
    }
    readonly property alias bookMenu: menu          // test hook
    function closeMenu() { menu.close() }
    function openMenuForRow(i, x, y) {         // render harness and tests
        var m = library.get(i)
        menu.ebookOnly = ebookOnlyBook(m.bookId)
        menu.hasEbook = hasEbookBook(m.bookId)
        menu.book = { bookId: m.bookId, title: m.title, author: m.author, series: m.series }
        menu.popup(root, x, y)
    }
    BookMenu {
        id: menu
        downloads: root.downloads
        onPlay: id => root.openBook(id)
        onRead: id => root.readBook(id)
        onShowFiltered: (kind, value) => root.showFiltered(kind, value)
    }

    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Books")

    function matches(m) {
        if (contentKind === "ebooks" && m.hasEbook !== true) return false
        if (contentKind === "audio" && m.hasAudio === false) return false
        if (kind === "continue" && !(m.progress > 0 && !m.isFinished)) return false
        if (kind === "author" && Fmt.authors(m.author).indexOf(kindValue) < 0) return false
        if (kind === "series" && Fmt.seriesName(m.series) !== kindValue) return false
        var words = query.toLowerCase().split(/\s+/)
        var hay = (m.title + " " + m.author + " " + m.narrator + " " + m.series).toLowerCase()
        for (var i = 0; i < words.length; ++i)
            if (words[i].length && hay.indexOf(words[i]) < 0) return false
        return true
    }
    function refreshAll() { gridModel.refresh(); listModel.refresh() }
    onQueryChanged: refreshAll()
    onKindChanged: refreshAll()
    onContentKindChanged: refreshAll()
    onKindValueChanged: refreshAll()

    function status(progress, finished, durationSec) {
        if (finished) return qsTr("Finished")
        if (durationSec <= 0)     // no audio: an ebook, whose progress is how much has been read
            return progress > 0 ? qsTr("Ebook · %1% read").arg(Math.round(progress * 100)) : qsTr("Ebook")
        if (progress > 0) return qsTr("%1% · %2 left").arg(Math.round(progress * 100)).arg(Fmt.duration(durationSec * (1 - progress)))
        return Fmt.duration(durationSec)
    }

    FilteredModel {
        id: gridModel
        model: root.library
        predicate: root.matches
        delegate: gridDelegate
    }
    FilteredModel {
        id: listModel
        model: root.library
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
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem) root.openBook(currentItem.bookId)
        Keys.onMenuPressed: if (currentItem) root.popupFor(currentItem, currentItem)
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Book covers")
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
            readonly property bool current: GridView.isCurrentItem
            readonly property string dl: root.dlStateOfItem(bookId)
            readonly property bool playing: root.playingId === bookId
            width: grid.cellWidth
            height: grid.cellHeight
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                             .arg(root.status(progress, isFinished, durationSec)) + (hasEbook ? qsTr(", has an ebook") : "") + (dl === "done" ? qsTr(", downloaded") : "")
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
                    // ebook badge: this item can be read
                    Rectangle {
                        visible: cell.hasEbook
                        x: parent.width - width - 6; y: 6
                        width: 22; height: 22; radius: 11
                        color: Qt.alpha("black", 0.6)
                        Glyph {
                            anchors.centerIn: parent
                            width: 14; height: 14
                            name: "ebook"; stroke: 2; color: "white"
                            Accessible.name: qsTr("Has an ebook")
                        }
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
                        Layout.fillWidth: true
                        text: cell.playing ? qsTr("Now playing") : root.status(cell.progress, cell.isFinished, cell.durationSec)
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
            TapHandler {
                onTapped: { grid.currentIndex = cell.index; grid.forceActiveFocus() }
                onDoubleTapped: root.openBook(cell.bookId)
            }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: { grid.currentIndex = cell.index; grid.forceActiveFocus(); root.popupFor(cell, cell) }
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
        Keys.onMenuPressed: if (currentItem) root.popupFor(currentItem, currentItem)
        headerPositioning: ListView.OverlayHeader
        ScrollBar.vertical: ScrollBar {}
        Keys.onReturnPressed: if (currentItem) root.openBook(currentItem.bookId)
        Accessible.role: Accessible.Table
        Accessible.name: qsTr("Book list")

        readonly property int pad: 16
        readonly property bool showNarrator: width >= 900
        readonly property bool showProgress: width >= 620
        readonly property int wDur: 84
        readonly property int wProg: 150
        readonly property int wAuthor: width < 620 ? 112 : Math.max(140, Math.min(220, width * 0.2))
        readonly property int wNarr: showNarrator ? Math.max(140, Math.min(200, width * 0.17)) : 0

        header: Rectangle {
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
            readonly property bool current: ListView.isCurrentItem
            readonly property bool playing: root.playingId === bookId
            readonly property string dl: root.dlStateOfItem(bookId)
            width: table.width
            height: 52
            leftPadding: table.pad; rightPadding: table.pad
            topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("%1, by %2, %3").arg(Fmt.cleanTitle(title)).arg(author)
                             .arg(root.status(progress, isFinished, durationSec)) + (dl === "done" ? qsTr(", downloaded") : "")
            onClicked: { table.currentIndex = index; table.forceActiveFocus() }
            onDoubleClicked: root.openBook(bookId)
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: { table.currentIndex = row.index; table.forceActiveFocus(); root.popupFor(row, row) }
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
                        Layout.fillWidth: true
                        text: Fmt.cleanTitle(row.title)
                        elide: Text.ElideRight
                        color: parent.parent.fg
                    }
                    Label {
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
                    Layout.preferredWidth: table.wAuthor
                    text: Fmt.authors(row.author).join(", ")
                    elide: Text.ElideRight
                    color: parent.fg2
                }
                Label {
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
                    Glyph {
                        visible: row.dl === "done"
                        Layout.preferredWidth: 13; Layout.preferredHeight: 13
                        name: "download"; stroke: 2.2; color: parent.parent.fg2
                        Accessible.name: qsTr("Downloaded")
                    }
                    Label {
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
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        visible: row.isFinished || row.progress <= 0
                        text: row.isFinished ? qsTr("Finished") : qsTr("Not started")
                        color: row.current && table.activeFocus ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                        font.pointSize: Theme.smallPt
                    }
                    RowLayout {
                        anchors.fill: parent
                        visible: !row.isFinished && row.progress > 0
                        spacing: 8
                        ThinProgress {
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignVCenter
                            value: row.progress
                        }
                        Label {
                            text: Math.round(row.progress * 100) + "%"
                            color: parent.parent.parent.fg2
                            font.pointSize: Theme.smallPt
                            font.features: { "tnum": 1 }
                            Layout.preferredWidth: 32
                            horizontalAlignment: Text.AlignRight
                        }
                    }
                }
            }
        }
    }

    // ---------------------------------------------------------------- empty
    EmptyState {
        anchors.fill: parent
        visible: (root.mode === "grid" ? gridModel.shownCount : listModel.shownCount) === 0
        heading: root.query.length ? qsTr("No results for “%1”").arg(root.query)
               : root.kind === "continue" ? qsTr("Nothing in progress")
               : qsTr("No books here")
        body: root.query.length ? qsTr("Check the spelling, or search by author, narrator or series.")
            : root.kind === "continue" ? qsTr("Books you start listening to appear here, so you can pick up where you left off.")
            : qsTr("Books added to your server library will show up here.")
    }
}
