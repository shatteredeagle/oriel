// SPDX-License-Identifier: MIT
import QtQuick
import QtQml.Models

// Filters any QAbstractItemModel (ListModel here, abp::LibraryModel later)
// without needing a C++ proxy: items that fail `predicate` leave the "shown"
// group. `predicate(m)` receives an object with the model roles.
DelegateModel {
    id: dm
    property var predicate: function (m) { return true }
    readonly property int shownCount: shown.count
    groups: [ DelegateModelGroup { id: shown; name: "shown"; includeByDefault: false } ]
    filterOnGroup: "shown"

    function refresh() {
        var n = items.count
        for (var i = 0; i < n; ++i)
            items.get(i).inShown = predicate(items.get(i).model)
    }
    onPredicateChanged: refresh()
    items.onChanged: refresh()
    Component.onCompleted: refresh()
}
