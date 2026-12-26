// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "../components"
import "../components/Fmt.js" as Fmt

// Series or Authors list for phones: one row per name with a strip of covers, the name, a line of
// context and the book count. A tap emits picked(name); the Library page turns that into
// win.openGroup(kind, name), which shows the filtered library (series in volume order).
// Built from the library model's roles only, like the desktop GroupView.
Item {
    id: root
    property QtObject library
    property string kind: "author"      // "author" | "series"
    property string query: ""
    readonly property int shownCount: rows.length
    readonly property bool wide: width >= 600
    property var rows: []
    readonly property alias view: view
    signal picked(string name)

    // The second line of a row: books finished, else the listening time, else (ebook-only rows have no time) the ebook count
    function detailText(e) {
        if (e.finished > 0) return qsTr("%1 finished").arg(e.finished)
        if (e.sec > 0) return Fmt.duration(e.sec)
        if (e.ebooks > 0) return Fmt.plural(e.ebooks, qsTr("ebook"), qsTr("ebooks"))
        return ""
    }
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
                e.books.push({ title: m.title, author: m.author, coverUrl: m.coverUrl, seq: seq(m) })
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
            if (kind === "series") o.books.sort(function (a, b) { return a.seq - b.seq })    // volume order
            var ex = Object.keys(o.extra)
            o.context = ex.length > 2 ? ex.slice(0, 2).join(", ") + qsTr(" and %1 more").arg(ex.length - 2) : ex.join(", ")
            o.strip = o.books.slice(0, wide ? 4 : 3)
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
    onWideChanged: rebuild()

    DelegateModel {
        id: reader
        model: root.library
        delegate: Item {}
        items.onChanged: root.rebuild()
    }
    // pause, finished mark or pulled position: roles change without a reset (finished counts)
    Connections { target: root.library; ignoreUnknownSignals: true; function onDataChanged() { Qt.callLater(root.rebuild) } }

    ListView {
        id: view
        anchors.fill: parent
        clip: true
        model: root.visible ? root.rows : []
        bottomMargin: 8
        ScrollBar.vertical: ScrollBar {}
        Accessible.role: Accessible.List
        Accessible.name: root.kind === "author" ? qsTr("Authors") : qsTr("Series")
        delegate: ItemDelegate {
            id: row
            required property int index
            required property var modelData
            readonly property string name: modelData.name
            width: view.width
            height: 72
            leftPadding: 16; rightPadding: 16; topPadding: 0; bottomPadding: 0
            Accessible.name: qsTr("%1, %2, %3").arg(name).arg(Fmt.plural(modelData.count, qsTr("book"), qsTr("books")))
                             .arg(modelData.finished > 0 ? qsTr("%1 finished").arg(modelData.finished) : qsTr("none finished"))
            onClicked: root.picked(name)
            background: Rectangle {
                color: row.pressed ? Theme.hover : "transparent"
                Rectangle { anchors.bottom: parent.bottom; x: 16; width: parent.width - 32; height: 1; color: Theme.separator }
            }
            contentItem: RowLayout {
                spacing: 12
                // covers overlap by 12 dp so three fit beside the text on a 360 dp screen
                Item {
                    Layout.preferredWidth: 44 + (root.wide ? 3 : 2) * 16
                    Layout.preferredHeight: 44
                    Repeater {
                        model: row.modelData.strip
                        CoverImage {
                            required property int index
                            required property var modelData
                            x: index * 16; z: -index
                            width: 44; height: 44
                            title: modelData.title; author: modelData.author; source: modelData.coverUrl
                            radius: 4
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 1
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: row.name; elide: Text.ElideRight; font.weight: Font.DemiBold }
                    Label {
                        textFormat: Text.PlainText
                        Layout.fillWidth: true
                        visible: text.length > 0
                        text: row.modelData.context
                        elide: Text.ElideRight; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                    }
                }
                ColumnLayout {
                    spacing: 1
                    Label {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignRight
                        text: Fmt.plural(row.modelData.count, qsTr("book"), qsTr("books"))
                    }
                    Label {
                        textFormat: Text.PlainText
                        Layout.alignment: Qt.AlignRight
                        visible: text.length > 0
                        text: root.detailText(row.modelData)
                        color: Theme.secondaryText; font.pointSize: Theme.smallPt
                    }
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
