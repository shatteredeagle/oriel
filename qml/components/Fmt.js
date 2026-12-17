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
    return h > 0 ? h + " h " + m + " m" : m + " m"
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
