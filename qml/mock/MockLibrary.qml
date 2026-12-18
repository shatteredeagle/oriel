// SPDX-License-Identifier: MIT
import QtQuick
import "MockData.js" as Data
import "../components/Fmt.js" as Fmt

// Stand-in for abp::LibraryModel. Same role names as SPEC.md, plus the
// sortKey / sortDescending properties the real model already has
// (0 title, 1 author, 2 series, 3 added, 4 progress; 5 duration is a contract
// request, see docs/contract-requests.md).
ListModel {
    id: model
    property int sortKey: 0
    property bool sortDescending: false
    property string libraryId: ""            // "" or the first library: everything; the second mock library: a subset
    readonly property int totalCount: Data.books.length
    property var _rows: []
    property var ebookOnlyIds: []            // books that have no audio, only an ebook
    property var withEbookIds: []            // audiobooks that also have an ebook
    function isEbookOnly(id) { return ebookOnlyIds.indexOf(id) >= 0 }
    function hasEbook(id) { return ebookOnlyIds.indexOf(id) >= 0 || withEbookIds.indexOf(id) >= 0 || companionIds[id] !== undefined }
    property var companionIds: ({})          // audiobook id -> id of the separate ebook item that was merged into it
    property var ebookProgressById: ({})     // ebook item id (or entry id) -> reading progress 0..1
    function ebookItemIdOf(id) { return companionIds[id] !== undefined ? companionIds[id] : id }
    function ebookFormat(id) { return withEbookIds.indexOf(id) >= 0 || companionIds[id] !== undefined ? "epub" : ebookOnlyIds.indexOf(id) >= 0 ? (id === ebookOnlyIds[ebookOnlyIds.length - 1] && ebookOnlyIds.length > 1 ? "pdf" : "epub") : "" }

    function _title(b) { return b.title.toLowerCase().replace(/^(the|a|an)\s+/, "") }
    function _seq(b) { var i = Fmt.seriesIndex(b.series); return i.length ? parseFloat(i) : 0 }
    function _cmp(a, b) {
        var r = 0
        switch (sortKey) {
        case 1: r = a.author.localeCompare(b.author); break
        case 2:
            if (!a.series.length || !b.series.length) r = a.series.length ? -1 : (b.series.length ? 1 : 0)
            else r = Fmt.seriesName(a.series).localeCompare(Fmt.seriesName(b.series)) || _seq(a) - _seq(b)
            break
        case 3: r = a.addedAt - b.addedAt; break
        case 4: r = (a.isFinished ? 2 : a.progress) - (b.isFinished ? 2 : b.progress); break
        case 5: r = a.durationSec - b.durationSec; break
        }
        if (r === 0) r = _title(a).localeCompare(_title(b))
        return sortDescending ? -r : r
    }
    function rebuild() {
        var rows = []
        for (var i = 0; i < Data.books.length; ++i) {
            var b = Data.books[i]
            if (libraryId === "audio-dramas" && Fmt.hash(b.bookId) % 5 !== 0) continue
            rows.push({
                bookId: b.bookId, title: b.title, author: b.author,
                narrator: b.narrator, series: b.series,
                durationSec: b.durationSec,
                coverUrl: b.hasCover ? Qt.resolvedUrl("../../mockups/covers/" + b.bookId + ".jpg").toString() : "",
                progress: b.progress, isFinished: b.isFinished, addedAt: b.addedAt,
                hasAudio: ebookOnlyIds.indexOf(b.bookId) < 0, hasEbook: hasEbook(b.bookId),
                ebookItemId: ebookItemIdOf(b.bookId), ebookProgress: ebookProgressById[ebookItemIdOf(b.bookId)] || 0
            })
        }
        rows.sort(_cmp)
        clear()
        for (var j = 0; j < rows.length; ++j) append(rows[j])
    }
    onSortKeyChanged: rebuild()
    onSortDescendingChanged: rebuild()
    onLibraryIdChanged: rebuild()
    onEbookOnlyIdsChanged: rebuild()
    onWithEbookIdsChanged: rebuild()
    onCompanionIdsChanged: rebuild()
    onEbookProgressByIdChanged: rebuild()
    Component.onCompleted: rebuild()

    function indexOfBook(id) {
        for (var i = 0; i < count; ++i) if (get(i).bookId === id) return i
        return -1
    }
}
