// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "../components"
import "../components/Fmt.js" as Fmt

// Title page (docs/mobile/android-design.md 4.4): what a tap on a book opens on a phone.
// Header (cover, title, tappable author and series, narrator, duration, formats), a full width primary
// button, equal secondary buttons, a download row per format, the status line, chapters (the current one
// and its neighbours, expandable), description and the bookmark count.
//
// Data: the `library` roles for the header; `library.itemDetail(bookId)` for description and chapters when
// the backend has it (an object { description, chapters: [{ title, startSec, endSec }] } or null, with a
// `itemDetailReady(bookId)` signal when it arrives); `player.chapters` when this book is the loaded one;
// `downloads.stateOf` for download state.
Item {
    id: root
    required property QtObject library
    required property QtObject player
    required property QtObject session
    required property QtObject downloads
    required property QtObject reader
    required property var win
    property string bookId

    readonly property bool twoColumns: (win && win.width ? win.width : width) >= 840
    readonly property alias kit: bookKit
    readonly property alias row: finder.row
    readonly property bool known: row !== null
    readonly property bool ebookOnly: known && !row.hasAudio
    readonly property bool hasAudio: known && row.hasAudio
    readonly property bool hasEbook: known && row.hasEbook
    readonly property bool loadedHere: bookKit.isLoaded(bookId)
    readonly property bool playingHere: loadedHere && player.playing
    readonly property real readFraction: !known ? 0 : ebookOnly ? Math.max(row.progress, row.ebookProgress) : row.ebookProgress
    readonly property real secondsLeft: !known ? 0 : loadedHere ? Math.max(0, row.durationSec - player.positionSec) : row.durationSec * (1 - row.progress)
    readonly property bool started: known && (ebookOnly ? readFraction > 0 : row.progress > 0)
    readonly property string primaryText: {
        if (!known) return qsTr("Listen")
        if (ebookOnly) return started && !row.isFinished ? qsTr("Continue reading · %1%").arg(Math.round(readFraction * 100)) : qsTr("Read")
        if (playingHere) return qsTr("Pause")
        if (row.isFinished) return qsTr("Listen again")
        return started ? qsTr("Continue · %1 left").arg(Fmt.clock(secondsLeft)) : qsTr("Listen")
    }
    readonly property bool needsServer: known && Fmt.libraryOffline(library) && bookKit.dlStateOfItem(bookId) !== "done"
    readonly property bool showRead: hasEbook && !ebookOnly
    readonly property string readText: readFraction > 0 ? qsTr("Read · %1%").arg(Math.round(readFraction * 100)) : qsTr("Read")
    readonly property bool showReadAlong: hasEbook && !ebookOnly && !!reader && reader.available === true && loadedHere
    readonly property string statusText: !known ? "" : bookKit.status(row.progress, row.isFinished, row.durationSec, row.ebookProgress, row.hasEbook)

    BookKit { id: bookKit; library: root.library; player: root.player; downloads: root.downloads; reader: root.reader; win: root.win }

    // ------------------------------------------------------------ data
    DelegateModel {
        id: finder
        model: root.library
        delegate: Item {}
        property var row: null
        function reload() {
            var n = items.count
            for (var i = 0; i < n; ++i) {
                var m = items.get(i).model
                if (m.bookId === root.bookId) {
                    row = { bookId: m.bookId, title: m.title, author: m.author, narrator: m.narrator, series: m.series,
                            durationSec: m.durationSec, coverUrl: m.coverUrl, progress: m.progress, isFinished: m.isFinished,
                            hasAudio: m.hasAudio, hasEbook: m.hasEbook, ebookProgress: m.ebookProgress }
                    return
                }
            }
            row = null
        }
        items.onChanged: reload()
        Component.onCompleted: reload()
    }
    Timer { id: debounce; interval: 250; onTriggered: finder.reload() }
    Connections {       // progress changes arrive as dataChanged, not as inserted rows
        target: root.library
        ignoreUnknownSignals: true
        function onDataChanged() { debounce.restart() }
        function onItemDetailReady() { root.loadDetail() }
    }
    onBookIdChanged: { finder.reload(); loadDetail() }

    property var detail: null
    function loadDetail() { detail = library && typeof library.itemDetail === "function" ? library.itemDetail(bookId) : null }
    Component.onCompleted: loadDetail()

    // chapters of the loaded book, read from the player's model when the library has no detail
    property var playerChapters: []
    DelegateModel {
        id: chapterReader
        model: root.loadedHere && root.player ? root.player.chapters : null
        delegate: Item {}
        function rebuild() {
            var out = [], n = items.count
            for (var i = 0; i < n; ++i) { var m = items.get(i).model; out.push({ title: m.title, startSec: m.startSec, endSec: m.endSec }) }
            root.playerChapters = out
        }
        items.onChanged: rebuild()
        Component.onCompleted: rebuild()
    }
    readonly property var chapterList: ebookOnly ? [] : detail && detail.chapters && detail.chapters.length ? detail.chapters : (loadedHere ? playerChapters : [])
    readonly property string description: detail && detail.description ? detail.description : ""
    readonly property real positionSec: !known ? 0 : loadedHere ? player.positionSec : row.progress * row.durationSec
    readonly property int currentChapter: {
        var c = chapterList, idx = 0
        for (var i = 0; i < c.length; ++i) if (c[i].startSec <= positionSec + 0.5) idx = i
        return idx
    }
    property bool chaptersExpanded: false
    property bool descriptionExpanded: false
    // collapsed: the current chapter and its neighbours (the first three at the start of the book)
    readonly property var shownChapters: {
        var c = chapterList, out = []
        if (chaptersExpanded || c.length <= 3) { for (var i = 0; i < c.length; ++i) out.push(i); return out }
        var first = Math.max(0, Math.min(currentChapter - 1, c.length - 3))
        for (var j = first; j < first + 3; ++j) out.push(j)
        return out
    }
    readonly property int bookmarkCount: loadedHere && player.bookmarks && player.bookmarks.count !== undefined ? player.bookmarks.count : 0

    // ------------------------------------------------------------ downloads
    // An ebook-only title downloads its ebook; an audiobook has its audio plus, when it has one, its ebook.
    readonly property string ebookItem: bookKit.ebookItemOf(bookId)
    readonly property string audioKey: hasAudio ? bookId : ""
    readonly property string ebookKey: hasEbook ? bookKit.ebookKey(ebookItem) : ""
    DelegateModel {
        id: dlReader
        model: root.downloads && root.downloads.model ? root.downloads.model : null
        delegate: Item {}
    }
    function dlRow(key) {
        if (!downloads || !key) return null
        var r = downloads.revision
        var n = dlReader.items.count
        for (var i = 0; i < n; ++i) { var m = dlReader.items.get(i).model; if (m.bookId === key) return { progress: m.progress, sizeBytes: m.sizeBytes, error: m.error ? String(m.error) : "" } }
        return null
    }
    function sizeText(bytes) {
        if (!(bytes > 0)) return ""
        return bytes >= 1073741824 ? qsTr("%1 GB").arg((bytes / 1073741824).toFixed(1)) : qsTr("%1 MB").arg(Math.max(1, Math.round(bytes / 1048576)))
    }

    // ------------------------------------------------------------ actions
    function primaryAction() {
        if (ebookOnly) { bookKit.read(bookId); return }
        if (playingHere) { player.pause(); return }
        bookKit.listen(bookId)
        if (win) win.openNowPlaying()
    }
    function openMore() {
        if (!win || !known) return
        win.openSheet(bookSheetC, { win: win, library: library, player: player, downloads: downloads, reader: reader,
                                    bookId: bookId, title: row.title, author: row.author, series: row.series })
    }
    function back() { if (StackView.view && StackView.view.depth > 1) StackView.view.pop() }
    Component { id: bookSheetC; BookSheet {} }

    // ------------------------------------------------------------ parts
    component ActionButton: Button {
        id: ab
        property bool primary: false
        property bool busy: false            // a load in progress: a spinner beside the text (R3U-1)
        implicitHeight: primary ? 56 : 48
        font.weight: Font.DemiBold
        font.pointSize: primary ? Theme.basePt * 1.1 : Theme.basePt
        background: Rectangle {
            radius: 12
            color: ab.primary ? (ab.pressed ? Qt.darker(Theme.highlight, 1.15) : Theme.highlight) : (ab.pressed ? Theme.hover : "transparent")
            border.width: ab.primary ? 0 : 1
            border.color: Theme.separator
            opacity: ab.enabled ? 1 : 0.5
        }
        contentItem: RowLayout {
            spacing: 8
            Item { Layout.fillWidth: true }
            BusyIndicator {
                objectName: "buttonBusy"
                visible: ab.busy
                running: visible
                implicitWidth: 24; implicitHeight: 24
                palette.dark: ab.primary ? Theme.highlightedText : Theme.text
                Accessible.ignored: true
            }
            Label {
                textFormat: Text.PlainText
                text: ab.text
                font: ab.font
                color: ab.primary ? Theme.highlightedText : Theme.text
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                Layout.maximumWidth: ab.availableWidth - (ab.busy ? 32 : 0)
            }
            Item { Layout.fillWidth: true }
        }
    }
    component SectionTitle: Label {
        font.weight: Font.DemiBold
        font.pointSize: Theme.basePt * 1.1
        Accessible.role: Accessible.Heading
    }
    // one line like "Audio · 412 MB   Downloaded   [Remove]"
    component DownloadRow: RowLayout {
        id: dr
        property string label
        property string key
        readonly property string state: { root.downloads && root.downloads.revision; return root.downloads && key ? root.downloads.stateOf(key) : "" }
        readonly property var info: root.dlRow(key)
        readonly property string stateText: state === "done" ? qsTr("Downloaded")
            : state === "queued" ? (root.downloads && root.downloads.waitingForWifi === true ? qsTr("Waiting for Wi-Fi")
                                    : info && info.error ? info.error : qsTr("Queued"))
            : state === "downloading" ? qsTr("%1%").arg(Math.round((info ? info.progress : 0) * 100))
            : state === "failed" ? (info && info.error ? qsTr("Failed: %1").arg(info.error) : qsTr("Failed")) : qsTr("Not downloaded")
        readonly property string actionText: state === "done" ? qsTr("Remove") : state === "queued" || state === "downloading" ? qsTr("Cancel")
            : state === "failed" ? qsTr("Retry") : qsTr("Download")
        spacing: 8
        Glyph {
            Layout.preferredWidth: 20; Layout.preferredHeight: 20
            name: dr.state === "done" ? "check" : "download"; stroke: 2
            color: dr.state === "done" ? Theme.highlight : Theme.secondaryText
        }
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 0
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: dr.info && dr.info.sizeBytes > 0 ? qsTr("%1 · %2").arg(dr.label).arg(root.sizeText(dr.info.sizeBytes)) : dr.label
                elide: Text.ElideRight
            }
            Label {
                textFormat: Text.PlainText
                objectName: "dlState"
                text: dr.stateText
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }
        }
        ActionButton {
            objectName: "dlAction"
            text: dr.actionText
            Layout.preferredWidth: 112
            onClicked: {
                if (dr.state === "done") root.kit.confirmRemoveDownload(root.downloads, dr.key, root.known ? root.row.title : "")
                else if (dr.state === "queued" || dr.state === "downloading") root.downloads.cancel(dr.key)
                else root.downloads.download(dr.key)
            }
        }
    }

    Rectangle { anchors.fill: parent; color: Theme.base }

    // top bar
    Item {
        id: topBar
        width: parent.width
        height: 56 + Theme.contentTop      // draws behind the status bar on iOS
        z: 2
        Accessible.role: Accessible.ToolBar
        Accessible.name: qsTr("Title toolbar")
        GlyphButton {
            x: 8
            anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: Theme.contentTop / 2
            implicitWidth: 48; implicitHeight: 48; glyphSize: 22
            glyph: "down"; rotation: 90
            tip: qsTr("Back")
            onClicked: root.back()
        }
        MoreButton {
            objectName: "bookMore"
            x: parent.width - width - 8
            anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: Theme.contentTop / 2
            visible: root.known
            tip: qsTr("More actions")
            onClicked: root.openMore()
        }
    }

    Flickable {
        id: scroller
        anchors.top: topBar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        contentWidth: width
        contentHeight: layout.implicitHeight + 24
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        ScrollBar.vertical: ScrollBar {}

        GridLayout {
            id: layout
            x: 16
            width: scroller.width - 32
            columns: root.twoColumns ? 2 : 1
            columnSpacing: 32
            rowSpacing: 20

            // ------------------------------------------------ header and actions
            ColumnLayout {
                Layout.fillWidth: true
                Layout.preferredWidth: root.twoColumns ? 360 : -1
                Layout.maximumWidth: root.twoColumns ? 360 : -1
                Layout.alignment: Qt.AlignTop
                spacing: 12

                CoverImage {
                    Layout.alignment: Qt.AlignHCenter
                    Layout.preferredWidth: root.twoColumns ? 280 : Math.min(layout.width * 0.5, 220)
                    Layout.preferredHeight: Layout.preferredWidth
                    title: root.known ? root.row.title : ""
                    author: root.known ? root.row.author : ""
                    source: root.known ? root.row.coverUrl : ""
                    radius: 8
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    visible: root.known
                    text: root.known ? Fmt.cleanTitle(root.row.title) : ""
                    font.pointSize: Theme.titlePt
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    Accessible.role: Accessible.Heading
                }
                // author and series are links to the filtered library
                Repeater {
                    model: root.known ? Fmt.authors(root.row.author) : []
                    Item {
                        id: authorLink
                        required property string modelData
                        objectName: "authorLink"
                        Layout.fillWidth: true
                        Layout.preferredHeight: 48
                        Accessible.role: Accessible.Link
                        Accessible.name: qsTr("Author %1, show their books").arg(modelData)
                        Accessible.onPressAction: root.win.openGroup("author", modelData)
                        Label {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            width: Math.min(implicitWidth, parent.width)
                            text: authorLink.modelData
                            color: Theme.highlight
                            elide: Text.ElideRight
                            horizontalAlignment: Text.AlignHCenter
                        }
                        TapHandler { onTapped: root.win.openGroup("author", authorLink.modelData) }
                    }
                }
                Item {
                    id: seriesLink
                    objectName: "seriesLink"
                    visible: root.known && Fmt.seriesName(root.row.series).length > 0
                    Layout.fillWidth: true
                    Layout.preferredHeight: visible ? 48 : 0
                    readonly property string name: root.known ? Fmt.seriesName(root.row.series) : ""
                    readonly property string index: root.known ? Fmt.seriesIndex(root.row.series) : ""
                    Accessible.role: Accessible.Link
                    Accessible.name: qsTr("Series %1, show the series").arg(name)
                    Accessible.onPressAction: root.win.openGroup("series", name)
                    Label {
                        textFormat: Text.PlainText
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, parent.width)
                        text: seriesLink.index.length ? qsTr("%1 · Book %2").arg(seriesLink.name).arg(seriesLink.index) : seriesLink.name
                        color: Theme.highlight
                        elide: Text.ElideRight
                        horizontalAlignment: Text.AlignHCenter
                    }
                    TapHandler { onTapped: root.win.openGroup("series", seriesLink.name) }
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.fillWidth: true
                    visible: root.known && root.row.narrator.length > 0
                    text: qsTr("Narrated by %1").arg(root.known ? root.row.narrator : "")
                    color: Theme.secondaryText
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                }
                RowLayout {
                    Layout.alignment: Qt.AlignHCenter
                    spacing: 8
                    Label {
                        textFormat: Text.PlainText
                        visible: root.hasAudio
                        text: root.known ? Fmt.duration(root.row.durationSec) : ""
                        color: Theme.secondaryText
                    }
                    Glyph {
                        visible: root.hasAudio
                        Layout.preferredWidth: 16; Layout.preferredHeight: 16
                        name: "headphones"; stroke: 2; color: Theme.secondaryText
                        Accessible.name: qsTr("Audiobook")
                    }
                    Glyph {
                        visible: root.hasEbook
                        Layout.preferredWidth: 16; Layout.preferredHeight: 16
                        name: "ebook"; stroke: 2; color: Theme.secondaryText
                        Accessible.name: qsTr("Ebook")
                    }
                }

                ActionButton {
                    id: primary
                    objectName: "primaryButton"
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    primary: true
                    visible: root.known
                    text: root.primaryText
                    busy: (root.loadedHere && root.player.loading === true) || (!!root.win && !!root.win.continuity && root.win.continuity.pending === true)
                    onClicked: root.primaryAction()
                }
                // The library is the saved copy (no server) and this title is not downloaded: Listen / Read would fail (R3U-14)
                Label {
                    objectName: "needsServerNote"
                    Layout.fillWidth: true
                    visible: root.needsServer
                    text: qsTr("Not downloaded. It needs the server to play, and the server cannot be reached.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    visible: root.showRead || root.showReadAlong
                    uniformCellSizes: true
                    ActionButton {
                        objectName: "readButton"
                        Layout.fillWidth: true
                        visible: root.showRead
                        text: root.readText
                        onClicked: bookKit.read(root.bookId)
                    }
                    ActionButton {
                        objectName: "readAlongButton"
                        Layout.fillWidth: true
                        visible: root.showReadAlong
                        text: qsTr("Read Along")
                        onClicked: bookKit.readAlong(root.bookId)
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    objectName: "statusLine"
                    Layout.fillWidth: true
                    visible: text.length > 0
                    text: root.statusText
                    color: root.known && root.row.isFinished ? Theme.highlight : Theme.secondaryText
                    horizontalAlignment: Text.AlignHCenter
                    font.weight: root.known && root.row.isFinished ? Font.DemiBold : Font.Normal
                }
                ActionButton {
                    objectName: "markFinishedButton"
                    Layout.fillWidth: true
                    visible: root.known && bookKit.canMark
                    text: root.known && root.row.isFinished ? qsTr("Mark as not finished") : qsTr("Mark as finished")
                    onClicked: bookKit.toggleFinished(root.bookId, root.row.title)
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    spacing: 8
                    visible: !!root.downloads && (root.audioKey.length > 0 || root.ebookKey.length > 0)
                    SectionTitle { text: qsTr("Downloads") }
                    DownloadRow {
                        objectName: "audioDownload"
                        Layout.fillWidth: true
                        visible: root.audioKey.length > 0 && !!root.downloads
                        label: qsTr("Audio"); key: root.audioKey
                    }
                    DownloadRow {
                        objectName: "ebookDownload"
                        Layout.fillWidth: true
                        visible: root.ebookKey.length > 0 && !!root.downloads
                        label: qsTr("Ebook"); key: root.ebookKey
                    }
                }
            }

            // ------------------------------------------------ chapters, description
            ColumnLayout {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                spacing: 12

                ColumnLayout {
                    visible: root.chapterList.length > 0
                    Layout.fillWidth: true
                    spacing: 0
                    RowLayout {
                        Layout.fillWidth: true
                        SectionTitle { Layout.fillWidth: true; text: qsTr("Chapters") }
                        Label { textFormat: Text.PlainText; text: Fmt.plural(root.chapterList.length, qsTr("chapter"), qsTr("chapters")); color: Theme.secondaryText; font.pointSize: Theme.smallPt }
                    }
                    Repeater {
                        model: root.shownChapters
                        ItemDelegate {
                            id: chap
                            required property int modelData
                            readonly property var ch: root.chapterList[modelData]
                            readonly property bool current: modelData === root.currentChapter && root.started
                            objectName: "chapterRow"
                            Layout.fillWidth: true
                            implicitHeight: 52
                            leftPadding: 0; rightPadding: 0; topPadding: 0; bottomPadding: 0
                            Accessible.name: qsTr("%1, starts at %2").arg(ch.title).arg(Fmt.clock(ch.startSec)) + (current ? qsTr(", current chapter") : "")
                            onClicked: bookKit.listen(root.bookId, ch.startSec)
                            background: Rectangle {
                                color: chap.pressed ? Theme.hover : "transparent"
                                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
                            }
                            contentItem: RowLayout {
                                spacing: 12
                                Label {
                                    textFormat: Text.PlainText
                                    Layout.fillWidth: true
                                    text: chap.ch.title
                                    elide: Text.ElideRight
                                    color: chap.current ? Theme.highlight : Theme.text
                                    font.weight: chap.current ? Font.DemiBold : Font.Normal
                                }
                                Label {
                                    textFormat: Text.PlainText
                                    text: Fmt.clock(chap.ch.startSec)
                                    color: Theme.secondaryText
                                    font.features: { "tnum": 1 }
                                }
                            }
                        }
                    }
                    ActionButton {
                        objectName: "chaptersToggle"
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        visible: root.chapterList.length > 3
                        text: root.chaptersExpanded ? qsTr("Show fewer chapters") : qsTr("Show all %1 chapters").arg(root.chapterList.length)
                        onClicked: root.chaptersExpanded = !root.chaptersExpanded
                    }
                }

                ItemDelegate {
                    objectName: "bookmarksRow"
                    visible: root.bookmarkCount > 0
                    Layout.fillWidth: true
                    implicitHeight: 52
                    leftPadding: 0; rightPadding: 0
                    text: qsTr("Bookmarks · %1").arg(root.bookmarkCount)
                    Accessible.name: qsTr("%1 bookmarks, open the list").arg(root.bookmarkCount)
                    onClicked: if (root.win) root.win.openNowPlaying()
                    background: Rectangle { color: parent.pressed ? Theme.hover : "transparent" }
                    contentItem: RowLayout {
                        Glyph { Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "bookmark"; stroke: 2; color: Theme.secondaryText }
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: qsTr("Bookmarks · %1").arg(root.bookmarkCount) }
                    }
                }

                ColumnLayout {
                    visible: root.description.length > 0
                    Layout.fillWidth: true
                    spacing: 4
                    SectionTitle { text: qsTr("About") }
                    Label {
                        textFormat: Text.PlainText
                        id: descLabel
                        objectName: "description"
                        Layout.fillWidth: true
                        text: root.description
                        wrapMode: Text.Wrap
                        maximumLineCount: root.descriptionExpanded ? 1000 : 6
                        elide: Text.ElideRight
                        color: Theme.text
                    }
                    ActionButton {
                        objectName: "descriptionToggle"
                        Layout.fillWidth: true
                        visible: descLabel.truncated || root.descriptionExpanded
                        text: root.descriptionExpanded ? qsTr("Show less") : qsTr("Show more")
                        onClicked: root.descriptionExpanded = !root.descriptionExpanded
                    }
                }
            }
        }
    }

    EmptyState {
        anchors.fill: parent
        anchors.topMargin: topBar.height
        visible: !root.known
        heading: qsTr("This title isn’t in the library")
        body: qsTr("It may have been removed on the server, or belong to another library.")
    }
}
