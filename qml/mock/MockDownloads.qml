// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for the contract-request `Downloads` object (docs/contract-requests.md).
// An object with a list `model` of downloads; one Timer advances the active one when `simulate` is on.
//   roles: bookId title author coverUrl sizeBytes progress(0..1) status("queued"|"downloading"|"done"|"failed")
QtObject {
    id: dl
    property ListModel model: ListModel {}
    readonly property int count: model.count
    property var library                       // MockLibrary, for titles and durations
    property bool simulate: false              // tests and the live app turn this on; renders keep it still
    property int revision: 0                   // bumped on every change; stateOf() bindings depend on it
    property double cacheBytes: 318 * 1048576
    property int cacheLimitMB: 2048
    // device storage and the Wi-Fi rule, for the phone Downloads page (the C++ controller has them now)
    property double freeBytes: 41.2e9
    property double deviceBytes: 128e9
    property bool waitingForWifi: false
    property bool wifiOnly: true               // the Wi-Fi-only policy setting; the mock never goes metered by itself
    readonly property double totalBytes: { revision; var t = 0; for (var i = 0; i < model.count; ++i) if (model.get(i).status === "done") t += model.get(i).sizeBytes; return t }
    readonly property int activeCount: { revision; var n = 0; for (var i = 0; i < model.count; ++i) if (model.get(i).status === "queued" || model.get(i).status === "downloading") n++; return n }

    function _row(id) { for (var i = 0; i < model.count; ++i) if (model.get(i).bookId === id) return i; return -1 }
    function ebookKey(id) { return "ebook:" + id }
    function stateOf(id) { revision; var i = _row(id); return i < 0 ? "" : model.get(i).status }
    function download(id) {
        var i = _row(id)
        if (i >= 0 && model.get(i).status !== "failed") return
        var isEbook = id.indexOf("ebook:") === 0
        var itemId = isEbook ? id.substring(6) : id
        var li = library.indexOfBook(itemId)
        for (var k = 0; li < 0 && isEbook && k < library.count; ++k)     // a companion ebook item merged into an entry
            if (library.ebookItemIdOf(library.get(k).bookId) === itemId) li = k
        if (li < 0) return
        var b = library.get(li)
        var row = { bookId: id, title: b.title, author: b.author, coverUrl: b.coverUrl.toString(),
                    sizeBytes: isEbook ? 1800000 : Math.round(b.durationSec * 16000), progress: 0, status: "queued",
                    itemId: itemId, isEbook: isEbook, error: "" }
        if (i >= 0) model.set(i, row); else model.append(row)
        revision++
    }
    function cancel(id) { remove_(id) }
    function remove(id) { remove_(id) }
    function remove_(id) { var i = _row(id); if (i >= 0) { model.remove(i); revision++ } }
    function removeAll() { model.clear(); revision++ }
    function clearCache() { cacheBytes = 0 }
    // demo state for renders: three finished, one half way, one waiting
    function seed(ids) {
        removeAll()
        for (var k = 0; k < ids.length; ++k) {
            download(ids[k])
            var i = _row(ids[k])
            if (i < 0) continue
            model.setProperty(i, "status", k < 3 ? "done" : k === 3 ? "downloading" : "queued")
            model.setProperty(i, "progress", k < 3 ? 1 : k === 3 ? 0.42 : 0)
        }
        revision++
    }

    property Timer tick: Timer {
        interval: 250; repeat: true; running: dl.simulate && dl.activeCount > 0
        onTriggered: {
            for (var i = 0; i < dl.model.count; ++i) {
                var r = dl.model.get(i)
                if (r.status === "queued") { dl.model.setProperty(i, "status", "downloading"); break }
                if (r.status === "downloading") {
                    var p = Math.min(1, r.progress + 0.1)
                    dl.model.setProperty(i, "progress", p)
                    if (p >= 1) dl.model.setProperty(i, "status", "done")
                    break
                }
            }
            dl.revision++
        }
    }
}
