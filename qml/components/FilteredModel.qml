// SPDX-License-Identifier: MIT
import QtQuick
import QtQml.Models

// Filters any QAbstractItemModel (ListModel here, abp::LibraryModel later)
// without needing a C++ proxy: items that fail `predicate` leave the "shown"
// group. `predicate(m)` receives an object with the model roles.
DelegateModel {
    id: dm
    property var predicate: function (m) { return true }
    // passAll: the model is already narrowed (a C++ LibraryViewModel does the search and the filters), so every item is shown and
    // the predicate is not walked at all: a keystroke or a cleared search costs nothing here (R3U-11).
    property bool passAll: false
    readonly property int shownCount: passAll ? items.count : shown.count
    groups: [ DelegateModelGroup { id: shown; name: "shown"; includeByDefault: false } ]
    filterOnGroup: passAll ? "items" : "shown"
    onPassAllChanged: if (!passAll) refresh()

    // A model nobody looks at (the grid while the list is shown) does not walk the library on every keystroke: it marks itself
    // stale and catches up when it becomes active.
    property bool active: true
    property bool _stale: false
    onActiveChanged: if (active && _stale) refresh()
    function refresh() {
        if (passAll) return
        if (!active) { _stale = true; return }
        _stale = false
        var n = items.count
        for (var i = 0; i < n; ++i)
            items.get(i).inShown = predicate(items.get(i).model)
    }
    onPredicateChanged: refresh()
    items.onChanged: refresh()
    // A role change (progress, finished) is a dataChanged, not an items change: re-run the predicate, or a book that
    // just left "Continue Listening" stays on screen until the view is switched away and back.
    property Connections _src: Connections {
        target: dm.model instanceof QtObject ? dm.model : null
        ignoreUnknownSignals: true
        function onDataChanged() { Qt.callLater(dm.refresh) }
    }
    Component.onCompleted: refresh()
}
