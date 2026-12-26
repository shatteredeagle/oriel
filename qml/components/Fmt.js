// SPDX-License-Identifier: MIT
.pragma library
// Small formatting helpers shared by the views. No UI, no state.

function pad(n) { return n < 10 ? "0" + n : "" + n }

// 3725 -> "1:02:05", 125 -> "2:05"
function clock(sec) {
    sec = Math.max(0, Math.floor(sec))
    var h = Math.floor(sec / 3600), m = Math.floor(sec % 3600 / 60), s = sec % 60
    return h > 0 ? h + ":" + pad(m) + ":" + pad(s) : m + ":" + pad(s)
}

// 45300 -> "12 h 35 m"
function duration(sec) {
    var m = Math.round(sec / 60), h = Math.floor(m / 60)
    m = m % 60
    return h > 0 ? h + " h " + m + " m" : (sec > 0 && m === 0 ? "<1 m" : m + " m")
}

function cleanTitle(t) {
    return (t || "").replace(/\s*\((Unabridged|Abridged)[^)]*\)\s*$/i, "").trim()
}

// "Dune Messiah: Book Two" -> "Dune Messiah" (used on placeholder covers)
function mainTitle(t) {
    var c = cleanTitle(t), i = c.indexOf(":")
    return i > 0 ? c.substring(0, i) : c
}

// "Sherlock Holmes #9" -> "Sherlock Holmes"
// The library on screen is the saved copy because the server could not be reached (the same test as OfflineNotice): a book that is not
// downloaded cannot be played now (R3U-14).
function libraryOffline(lib) { return !!lib && lib.error !== undefined && String(lib.error).length > 0 && lib.count > 0 }
function seriesName(s) { return (s || "").replace(/\s*#[\d.]+$/, "") }
function seriesIndex(s) {
    var m = /#([\d.]+)$/.exec(s || "")
    return m ? m[1] : ""
}

// "A, B - translator" -> ["A", "B"]
function authors(a) {
    var parts = (a || "").split(/,\s*/), out = []
    for (var i = 0; i < parts.length; ++i) {
        var p = parts[i].replace(/\s+-\s+\w+$/, "").trim()
        if (p.length) out.push(p)
    }
    return out
}

function hash(str) {
    var h = 5381
    for (var i = 0; i < str.length; ++i) h = ((h << 5) + h + str.charCodeAt(i)) | 0
    return Math.abs(h)
}

// Muted, solid placeholder cover colour derived from the title.
function coverColor(seed) {
    var h = hash(seed || "")
    return Qt.hsla((h % 360) / 360, 0.26, 0.36 + ((h >> 9) % 8) / 100, 1)
}

function plural(n, one, many) { return n + " " + (n === 1 ? one : many) }

// Series header data from the books of one series (objects with the library model's roles).
// Volumes come in series order (the "#N"), unnumbered ones last, ties by title.
function seriesSort(books) {
    function seq(b) { var i = seriesIndex(b.series); return i.length ? parseFloat(i) : 1e9 }
    return books.slice().sort(function (a, b) {
        var d = seq(a) - seq(b)
        return d !== 0 ? d : (a.title || "").localeCompare(b.title || "")
    })
}
function seriesSummary(books, descending) {
    var sorted = seriesSort(books || []), out = { count: sorted.length, finished: 0, sec: 0, ebooks: 0, started: false,
                                                  authors: [], covers: [], next: null, books: sorted }, seen = {}, firstOpen = null, inProgress = null
    for (var i = 0; i < sorted.length; ++i) {
        var b = sorted[i]
        out.sec += b.durationSec > 0 ? b.durationSec : 0
        if (b.hasEbook === true || b.hasAudio === false) out.ebooks++
        if (b.isFinished) out.finished++
        else {
            if (!firstOpen) firstOpen = b
            if (!inProgress && (b.progress > 0 || b.ebookProgress > 0)) inProgress = b
        }
        if (b.progress > 0 || b.ebookProgress > 0 || b.isFinished) out.started = true
        var as = authors(b.author)
        for (var j = 0; j < as.length; ++j) if (!seen[as[j]]) { seen[as[j]] = 1; out.authors.push(as[j]) }
    }
    out.next = inProgress || firstOpen
    out.allDone = out.count > 0 && out.finished === out.count
    out.covers = sorted.slice(0, 4)      // the first volumes, whichever way the grid is ordered
    return out
}
