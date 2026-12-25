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
    property var finishedById: ({})          // book id -> true/false once the user marked it (overrides the mock data)
    property var markLog: []                 // [{ id, finished }] in call order (tests)
    signal finishedRequested(string bookId, bool finished)
    function entryOf(id) {
        if (indexOfBook(id) >= 0) return id
        for (var k in companionIds) if (companionIds[k] === id) return k
        return ""
    }
    // Stand-in for LibraryModel::nextInSeries: the next book with audio by series sequence, as { bookId, title, series }, or {}
    function nextInSeries(itemId) {
        var cur = indexOfBook(entryOf(itemId))
        if (cur < 0) return ({})
        var name = Fmt.seriesName(get(cur).series)
        if (!name.length) return ({})
        var seq = _seq(get(cur)), best = null, bestSeq = 1e9
        for (var i = 0; i < count; ++i) {
            var b = get(i)
            if (i === cur || Fmt.seriesName(b.series) !== name || isEbookOnly(b.bookId)) continue
            var q = _seq(b)
            if (q > seq && q < bestSeq) { best = b; bestSeq = q }
        }
        return best ? { bookId: best.bookId, title: best.title, series: name } : ({})
    }
    function titleOf(id) { var i = indexOfBook(entryOf(id)); return i >= 0 ? get(i).title : "" }
    function isFinishedBook(id) { var i = indexOfBook(entryOf(id)); return i >= 0 && get(i).isFinished }
    // Stand-in for LibraryModel::markFinished: the entry changes at once; finishing sets progress to 1, "not finished" keeps the position
    function markFinished(itemId, finished) {
        var id = entryOf(itemId)
        var i = indexOfBook(id)
        if (i < 0) return
        var o = Object.assign({}, finishedById); o[id] = finished; finishedById = o
        markLog = markLog.concat([{ id: id, finished: finished }])
        finishedRequested(id, finished)
    }
    property var lastUpdateById: ({})        // book id -> ms since epoch: "most recent first" on Home (0 = never)
    // catalog state, as on the real model: refresh() flips `loading` for a moment (a render or test may set either)
    property bool loading: false
    property string error: ""
    signal itemDetailReady(string bookId)
    signal refreshed()
    function refresh() { loading = true; refreshTimer.restart() }
    property Timer refreshTimer: Timer { interval: 600; onTriggered: { model.loading = false; model.refreshed() } }
    property var companionIds: ({})          // audiobook id -> id of the separate ebook item that was merged into it
    property var ebookProgressById: ({})     // ebook item id (or entry id) -> reading progress 0..1
    function ebookItemIdOf(id) { return companionIds[id] !== undefined ? companionIds[id] : id }
    function ebookFormat(id) { return withEbookIds.indexOf(id) >= 0 || companionIds[id] !== undefined ? "epub" : ebookOnlyIds.indexOf(id) >= 0 ? (id === ebookOnlyIds[ebookOnlyIds.length - 1] && ebookOnlyIds.length > 1 ? "pdf" : "epub") : "" }

    function _title(b) { return b.title.toLowerCase().replace(/^(the|a|an)\s+/, "") }
    function _seq(b) { var i = Fmt.seriesIndex(b.series); return i.length ? parseFloat(i) : 1e9 }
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
    function _build() {
        var rows = []
        for (var i = 0; i < Data.books.length; ++i) {
            var b = Data.books[i]
            if (libraryId === "audio-dramas" && Fmt.hash(b.bookId) % 5 !== 0) continue
            rows.push({
                bookId: b.bookId, title: b.title, author: b.author,
                narrator: b.narrator, series: b.series,
                durationSec: b.durationSec,
                coverUrl: b.hasCover ? Qt.resolvedUrl("../../mockups/covers/" + b.bookId + ".jpg").toString() : "",
                progress: finishedById[b.bookId] === true ? 1 : (finishedById[b.bookId] === false && b.isFinished ? 0 : b.progress),
                isFinished: finishedById[b.bookId] !== undefined ? finishedById[b.bookId] : b.isFinished, addedAt: b.addedAt,
                hasAudio: ebookOnlyIds.indexOf(b.bookId) < 0, hasEbook: hasEbook(b.bookId),
                ebookItemId: ebookItemIdOf(b.bookId), ebookProgress: ebookProgressById[ebookItemIdOf(b.bookId)] || 0,
                lastUpdate: lastUpdateById[b.bookId] || 0
            })
        }
        rows.sort(_cmp)
        return rows
    }
    function rebuild() {
        var rows = _build()
        clear()
        for (var j = 0; j < rows.length; ++j) append(rows[j])
    }
    // Like the real LibraryModel for a pause, a finished mark or a pulled position: the rows stay, the roles change in place
    // (dataChanged, no reset). Falls back to a rebuild when the order or the set of rows would change (e.g. sorted by progress).
    property int patchCount: 0
    function patch() {
        var rows = _build()
        if (sortKey === 4 || rows.length !== count) { rebuild(); return }
        for (var i = 0; i < rows.length; ++i) if (get(i).bookId !== rows[i].bookId) { rebuild(); return }
        var fields = ["progress", "isFinished", "ebookProgress", "lastUpdate"]
        for (var j = 0; j < rows.length; ++j)
            for (var f = 0; f < fields.length; ++f)
                if (get(j)[fields[f]] !== rows[j][fields[f]]) setProperty(j, fields[f], rows[j][fields[f]])
        patchCount++
    }
    onSortKeyChanged: rebuild()
    onSortDescendingChanged: rebuild()
    onLibraryIdChanged: rebuild()
    onEbookOnlyIdsChanged: rebuild()
    onWithEbookIdsChanged: rebuild()
    onCompanionIdsChanged: rebuild()
    onLastUpdateByIdChanged: patch()
    onFinishedByIdChanged: patch()
    onEbookProgressByIdChanged: patch()
    Component.onCompleted: rebuild()

    // Stand-in for the item-detail call (AbsClient::fetchItemDetail): description and chapters of one title.
    // The real model answers asynchronously (null first, then the itemDetailReady signal); the mock is immediate.
    function itemDetail(id) {
        var i = indexOfBook(id)
        if (i < 0) return null
        var b = get(i), total = b.durationSec, chapters = []
        if (total > 0) {
            var n = Math.max(6, Math.round(total / 2700)), h = Fmt.hash(b.title), w = [], sum = 0, k
            for (k = 0; k < n; ++k) { var x = 0.6 + ((h >> (k % 20)) + k * 7) % 9 / 10; w.push(x); sum += x }
            var t = 0
            for (k = 0; k < n; ++k) {
                var len = total * w[k] / sum
                chapters.push({ title: k === 0 ? qsTr("Opening Credits") : k === n - 1 ? qsTr("Epilogue") : qsTr("Chapter %1").arg(k), startSec: t, endSec: t + len })
                t += len
            }
        }
        return { description: qsTr("A public-domain classic, “%1” by %2. This is placeholder text from the mock library so the title page has a description to lay out: a few sentences long, enough to wrap onto several lines on a phone and to show the more and less control.").arg(Fmt.cleanTitle(b.title)).arg(b.author),
                 chapters: chapters }
    }
    function indexOfBook(id) {
        for (var i = 0; i < count; ++i) if (get(i).bookId === id) return i
        return -1
    }
}
