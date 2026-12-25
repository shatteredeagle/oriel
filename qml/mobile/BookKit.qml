// SPDX-License-Identifier: MIT
import QtQuick
import "../components"
import "../components/Fmt.js" as Fmt

// What the phone screens share about one title: the text of its status line and the actions behind
// Listen, Read and Read Along. Everything goes through the same five objects as the desktop
// AppWindow (library, player, downloads, reader) plus the MobileWindow `win`; each one may be null.
QtObject {
    id: kit
    property QtObject library
    property QtObject player
    property QtObject downloads
    property QtObject reader
    property var win
    // The window's one Prefs (a second object over the same store would hold stale values); a stand-alone kit (tests) has its own.
    property QtObject ownPrefs: Prefs {}
    property QtObject prefs: win && win.prefs ? win.prefs : ownPrefs

    function ebookOnlyBook(id) { return !!library && typeof library.isEbookOnly === "function" && library.isEbookOnly(id) }
    function hasEbookBook(id) { return !!library && typeof library.hasEbook === "function" && library.hasEbook(id) }
    function ebookItemOf(id) { return library && typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(id) : id }
    function ebookFormatOf(id) { return (library && typeof library.ebookFormat === "function" && library.ebookFormat(id)) || "epub" }
    function dlState(key) {
        if (!downloads || !key) return ""
        var r = downloads.revision          // re-evaluate callers when downloads change
        return downloads.stateOf(key)
    }
    function ebookKey(id) { return downloads && typeof downloads.ebookKey === "function" ? downloads.ebookKey(id) : "" }
    // a downloaded ebook-only item is the ebook file; an audiobook shows its audio download
    function dlStateOfItem(id) {
        return ebookOnlyBook(id) ? dlState(ebookKey(ebookItemOf(id))) : dlState(id)
    }
    readonly property bool canMark: !!library && typeof library.markFinished === "function"
    function isFinished(id) { return canMark && typeof library.isFinishedBook === "function" && library.isFinishedBook(id) }
    function markLabel(finished) { return finished ? qsTr("Mark as not finished") : qsTr("Mark as finished") }
    // flips the state of one title and shows the snackbar with Undo (MobileWindow owns the notice)
    function toggleFinished(id, title) { if (win && win.finishedActions) win.finishedActions.toggle(id, title) }
    // Remove Download deletes files: ask first, in a sheet (the Downloads page offers Undo instead). `dls` and `key` are captured by the caller.
    property Component _confirmC: ConfirmSheet {}
    function confirmRemoveDownload(dls, key, title) {
        if (!dls) return
        if (!win || typeof win.openSheet !== "function") { dls.remove(key); return }
        var s = win.openSheet(_confirmC, {
            title: qsTr("Remove this download?"),
            message: qsTr("%1 will be deleted from this device. It stays in your library and on the server; you can download it again later.").arg(Fmt.cleanTitle(title || "")),
            confirmText: qsTr("Remove") })
        if (s) s.confirmed.connect(function () { dls.remove(key) })
    }
    function isLoaded(id) { return !!player && player.hasBook && player.bookId === id }

    // "Listened 40% · Read 12%", "Finished", "5 h 3 m", "Ebook · 12% read" ... (the desktop wording)
    function status(progress, finished, durationSec, ebookProgress, hasEbook) {
        if (finished) return qsTr("Finished")
        if (durationSec > 0 && hasEbook === true) {
            var parts = []
            if (progress > 0) parts.push(qsTr("Listened %1%").arg(Math.round(progress * 100)))
            if (ebookProgress > 0) parts.push(qsTr("Read %1%").arg(Math.round(ebookProgress * 100)))
            return parts.length ? parts.join(" · ") : Fmt.duration(durationSec)
        }
        if (durationSec <= 0)
            return progress > 0 ? qsTr("Ebook · %1% read").arg(Math.round(progress * 100)) : qsTr("Ebook")
        if (progress > 0) return qsTr("%1% · %2 left").arg(Math.round(progress * 100)).arg(Fmt.duration(durationSec * (1 - progress)))
        return Fmt.duration(durationSec)
    }
    function formatName(audio, ebook) {
        return audio && ebook ? qsTr("audiobook and ebook") : ebook ? qsTr("ebook") : qsTr("audiobook")
    }

    // ---- actions (what AppWindow.openBook / readBook / readAlong do on the desktop)
    function listen(id, startSec) {
        if (!player) return
        if (ebookOnlyBook(id)) { read(id); return }
        if (startSec === undefined || startSec < 0) {          // no explicit place: continue from the format used last (docs/sync.md)
            if (win && win.continuity && win.continuity.active) { win.continuity.listen(id, true, prefs ? prefs.rateFor(id) : 0); return }
        }
        if (!isLoaded(id)) {
            if (win && win.continuity) win.continuity.lastLoadId = id
            player.loadBook(id)
            if (prefs) player.setRate(prefs.rateFor(id))
        }
        if (startSec !== undefined && startSec >= 0) player.seek(startSec)
        player.play()
    }
    function read(id) {
        if (!reader) return
        if (win && win.continuity && win.continuity.active) win.continuity.read(id, ebookItemOf(id), ebookFormatOf(id))
        else reader.openEbookItem(ebookItemOf(id), ebookFormatOf(id))
        if (win && typeof win.openReader === "function") win.openReader()
    }
    function readAlong(id) {
        listen(id)
        if (win && typeof win.openReader === "function") win.openReader()
    }
    function open(id) { if (win) win.openBook(id) }
    function closeSheet() { if (win && typeof win.closeSheet === "function") win.closeSheet() }
    function showFiltered(kind, value) { if (win) win.openGroup(kind, value) }
}
