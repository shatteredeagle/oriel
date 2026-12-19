// SPDX-License-Identifier: MIT
import QtQuick
import "../components"

// Wraps a plain content Item (SpeedSheet, SleepSheet, ChapterSheet ...: root is an Item with an implicitHeight and a
// closeRequested() signal) into a BottomSheet so MobileWindow.openSheet can host it like any other sheet.
BottomSheet {
    id: root
    property Item inner: null
    contentHeight: inner ? inner.implicitHeight : 0

    onInnerChanged: {
        if (!inner) return
        inner.parent = holder
        inner.width = Qt.binding(function () { return holder.width })
        if (inner.closeRequested) inner.closeRequested.connect(function () { root.close() })
    }
    Item { id: holder; width: parent ? parent.width : 0; height: root.inner ? root.inner.implicitHeight : 0 }
}
