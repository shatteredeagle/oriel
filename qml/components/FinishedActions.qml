// SPDX-License-Identifier: MIT
import QtQuick
import "Fmt.js" as Fmt

// "Mark as finished / Mark as not finished" for one book, a handful of books (multi-select) or a whole series
// (docs/sync.md, "Marking a book finished"). One place for the wording, the optimistic change and the Undo notice, shared by
// the desktop AppWindow and the phone MobileWindow.
//   library: the model; markFinished(id, finished) updates it at once and queues the request in the core
//   notify:  function(text, actionText, callback), the window's snackbar / undo bar
QtObject {
    id: kit
    property QtObject library
    property var notify: null

    readonly property bool available: !!library && typeof library.markFinished === "function"

    function label(finished) { return finished ? qsTr("Mark as not finished") : qsTr("Mark as finished") }
    function isFinished(id) { return available && typeof library.isFinishedBook === "function" && library.isFinishedBook(id) }

    function _say(text, undo) { if (notify) notify(text, qsTr("Undo"), undo) }

    // One book. `title` is only for the notice.
    function mark(id, finished, title) {
        if (!available || !id) return
        library.markFinished(id, finished)
        var t = Fmt.cleanTitle(title || "")
        _say(t.length ? (finished ? qsTr("Marked “%1” as finished").arg(t) : qsTr("Marked “%1” as not finished").arg(t))
                      : (finished ? qsTr("Marked as finished") : qsTr("Marked as not finished")),
             function () { library.markFinished(id, !finished) })
    }
    function toggle(id, title) { mark(id, !isFinished(id), title) }

    // Several books, one notice (a series, or a multi-selection). Books already in the wanted state are left alone.
    function markAll(ids, finished, what) {
        if (!available || !ids || !ids.length) return 0
        var changed = []
        for (var i = 0; i < ids.length; ++i)
            if (isFinished(ids[i]) !== finished) changed.push(ids[i])
        for (var j = 0; j < changed.length; ++j) library.markFinished(changed[j], finished)
        if (!changed.length) return 0
        var n = changed.length
        var text = what && what.length
            ? (finished ? qsTr("Marked %1 as finished (%2)").arg(what).arg(Fmt.plural(n, qsTr("book"), qsTr("books")))
                        : qsTr("Marked %1 as not finished (%2)").arg(what).arg(Fmt.plural(n, qsTr("book"), qsTr("books"))))
            : (finished ? qsTr("Marked %1 as finished").arg(Fmt.plural(n, qsTr("book"), qsTr("books")))
                        : qsTr("Marked %1 as not finished").arg(Fmt.plural(n, qsTr("book"), qsTr("books"))))
        _say(text, function () { for (var k = 0; k < changed.length; ++k) library.markFinished(changed[k], !finished) })
        return n
    }

    // The confirm text for a series: how many books will change.
    function seriesConfirm(name, ids, finished) {
        var n = 0
        for (var i = 0; ids && i < ids.length; ++i) if (isFinished(ids[i]) !== finished) n++
        return finished ? qsTr("Mark %1 in “%2” as finished?").arg(Fmt.plural(n, qsTr("book"), qsTr("books"))).arg(name)
                        : qsTr("Mark %1 in “%2” as not finished?").arg(Fmt.plural(n, qsTr("book"), qsTr("books"))).arg(name)
    }
}
