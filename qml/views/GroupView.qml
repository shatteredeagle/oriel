// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "../components"
import "../components/Fmt.js" as Fmt

// Authors or Series index: one row per name with a strip of its covers, a
// line of context (the series an author writes, or the authors of a series),
// book count, how many are finished, and total length.
// Built from the library model's roles only, so the C++ model needs no extras.
// Series are ordered by name; books inside a series by their "#N".
Rectangle {
    id: root
    property QtObject library
    property string kind: "author"      // "author" | "series"
    property string query: ""
    readonly property int shownCount: rows.length
    readonly property bool compact: width < 620
    property var rows: []
    signal picked(string name)
    color: Theme.base

    function seq(m) { var i = Fmt.seriesIndex(m.series); return i.length ? parseFloat(i) : 1e9 }
    // Authors and Series are rebuilt from the whole library; do that only while the list is on screen, and once when it appears.
    property bool _dirty: false
    onVisibleChanged: if (visible && _dirty) rebuild()
    function rebuild() {
        if (!visible) { _dirty = true; return }
        _dirty = false
        var map = {}, i, n = reader.items.count
        for (i = 0; i < n; ++i) {
            var m = reader.items.get(i).model
            var names = kind === "author" ? Fmt.authors(m.author)
                      : (m.series.length ? [Fmt.seriesName(m.series)] : [])
            for (var j = 0; j < names.length; ++j) {
                var e = map[names[j]] || (map[names[j]] = { name: names[j], count: 0, finished: 0, sec: 0, ebooks: 0, books: [], extra: {} })
                e.count++; e.sec += m.durationSec
                if (m.hasEbook === true) e.ebooks++
                if (m.isFinished) e.finished++
                e.books.push({ title: m.title, author: m.author, coverUrl: m.coverUrl, seq: seq(m), added: m.addedAt })
                var ctx = kind === "author" ? (m.series.length ? Fmt.seriesName(m.series) : "") : Fmt.authors(m.author)
                if (typeof ctx === "string") { if (ctx.length) e.extra[ctx] = 1 }
                else for (var c = 0; c < ctx.length; ++c) e.extra[ctx[c]] = 1
            }
        }
        var out = []
        for (var k in map) out.push(map[k])
        out.sort(function (a, b) { return a.name.replace(/^the\s+/i, "").localeCompare(b.name.replace(/^the\s+/i, "")) })
        for (i = 0; i < out.length; ++i) {
            var o = out[i]
            // covers come from the first books: in series order for series, in library order for authors
            if (kind === "series") o.books.sort(function (a, b) { return a.seq - b.seq })
            var ex = Object.keys(o.extra)
            o.context = ex.length > 2 ? ex.slice(0, 2).join(", ") + qsTr(" and %1 more").arg(ex.length - 2) : ex.join(", ")
            o.strip = o.books.slice(0, 4)
            delete o.books; delete o.extra
        }
        _all = out
        applyQuery()
    }
    // The search narrows the finished list of names; it does not walk the library again (R3U-11).
    property var _all: []
    function applyQuery() {
        var q = query.toLowerCase().trim(), out = []
        for (var i = 0; i < _all.length; ++i)
            if (!q.length || _all[i].name.toLowerCase().indexOf(q) >= 0) out.push(_all[i])
        rows = out
    }
    onKindChanged: rebuild()
    onQueryChanged: applyQuery()

    DelegateModel {
        id: reader
        model: root.library
        delegate: Item {}
        items.onChanged: root.rebuild()
    }
    // pause, finished mark or pulled position: roles change without a reset (finished counts)
    Connections { target: root.library; ignoreUnknownSignals: true; function onDataChanged() { Qt.callLater(root.rebuild) } }

    Rectangle {
        id: head
        width: parent.width; height: 28
        color: Theme.base
        z: 2
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 16; anchors.rightMargin: 16
            spacing: 12
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.leftMargin: root.compact ? 0 : strip.width + 12
                text: root.kind === "author" ? qsTr("Author") : qsTr("Series")
                color: Theme.secondaryText; font.pointSize: Theme.smallPt
            }
            Label { textFormat: Text.PlainText; text: qsTr("Books"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Layout.preferredWidth: 96 }
            Label { textFormat: Text.PlainText; text: qsTr("Total length"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Layout.preferredWidth: 90; horizontalAlignment: Text.AlignRight }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.separator }
    }
    // width of four 44 px covers and their gaps, for aligning the header
    Item { id: strip; width: 4 * 44 + 3 * 4; height: 1; visible: false }

    ListView {
        id: view
        anchors.fill: parent
        anchors.topMargin: head.height
        clip: true
        model: root.rows
        keyNavigationEnabled: true
        activeFocusOnTab: true
        onActiveFocusChanged: if (activeFocus && currentIndex < 0 && count > 0) currentIndex = 0
        Keys.onReturnPressed: if (currentItem) root.picked(currentItem.name)
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: root.kind === "author" ? qsTr("Authors") : qsTr("Series")
        delegate: ItemDelegate {
            id: row
            required property int index
            required property var modelData
            readonly property string name: modelData.name
            width: view.width
            height: 60
            leftPadding: 16; rightPadding: 16
            topPadding: 0; bottomPadding: 0
            highlighted: ListView.isCurrentItem
            Accessible.name: qsTr("%1, %2, %3").arg(name).arg(Fmt.plural(modelData.count, qsTr("book"), qsTr("books")))
                             .arg(modelData.finished > 0 ? qsTr("%1 finished").arg(modelData.finished) : qsTr("none finished"))
            onClicked: { view.currentIndex = index; view.forceActiveFocus(); root.picked(name) }
            background: Rectangle {
                color: row.highlighted && view.activeFocus ? Theme.highlight
                     : (row.index % 2 ? Theme.alternateBase : Theme.base)
                Rectangle { visible: row.hovered && !(row.highlighted && view.activeFocus); anchors.fill: parent; color: Theme.hover }
            }
            contentItem: RowLayout {
                spacing: 12
                readonly property bool sel: row.highlighted && view.activeFocus
                readonly property color fg: sel ? Theme.highlightedText : Theme.text
                readonly property color fg2: sel ? Qt.alpha(Theme.highlightedText, 0.8) : Theme.secondaryText
                Row {
                    visible: !root.compact
                    Layout.preferredWidth: strip.width
                    spacing: 4
                    Repeater {
                        model: row.modelData.strip
                        CoverImage {
                            required property var modelData
                            width: 44; height: 44
                            title: modelData.title; author: modelData.author; source: modelData.coverUrl
                            radius: 2
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: row.name; elide: Text.ElideRight; color: parent.parent.fg; font.weight: Font.DemiBold }
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.modelData.context
                        elide: Text.ElideRight; color: parent.parent.fg2; font.pointSize: Theme.smallPt
                    }
                }
                ColumnLayout {
                    Layout.preferredWidth: 96
                    spacing: 1
                    Label { textFormat: Text.PlainText; text: Fmt.plural(row.modelData.count, qsTr("book"), qsTr("books")); color: parent.parent.fg }
                    Label {
                        textFormat: Text.PlainText
                        text: row.modelData.finished > 0 ? qsTr("%1 finished").arg(row.modelData.finished) : ""
                        visible: text.length > 0
                        color: parent.parent.fg2; font.pointSize: Theme.smallPt
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    Layout.preferredWidth: 90
                    horizontalAlignment: Text.AlignRight
                    text: row.modelData.sec > 0 ? Fmt.duration(row.modelData.sec) : row.modelData.ebooks > 0 ? Fmt.plural(row.modelData.ebooks, qsTr("ebook"), qsTr("ebooks")) : ""; color: parent.fg2
                    font.features: { "tnum": 1 }
                }
            }
        }
    }
    EmptyState {
        anchors.fill: parent
        visible: root.rows.length === 0
        readonly property bool loadingFirst: !!root.library && root.library.loading === true && (root.library.count === undefined || root.library.count === 0)
        heading: root.query.length ? qsTr("No results for “%1”").arg(root.query)
               : loadingFirst ? qsTr("Loading your library")
               : root.kind === "author" ? qsTr("No authors yet") : qsTr("No series yet")
        body: loadingFirst ? qsTr("This takes a moment the first time.")
            : root.kind === "author" ? qsTr("Authors appear once books are in your library.")
                                     : qsTr("Books that belong to a series are grouped here.")
    }
}
