// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQml.Models
import "Fmt.js" as Fmt

// Banner above the books of one series (desktop library grid/list, phone series page): a fan of covers, the series
// name, authors, book count, total listening time, ebooks, progress through the series, a Continue / Start series
// button and a switch for the volume order. It reads the library model's roles only, so the C++ model needs nothing
// extra. It sits in a view's header, so it scrolls with the books.
Rectangle {
    id: root
    property QtObject library
    property QtObject source              // optional: a model already narrowed to this series (the C++ view); the walk then covers its books only
    property string name
    property bool compact: false          // phone: smaller covers, 48 dp touch targets
    property bool descending: false       // volume order shown last-to-first
    readonly property var summary: _summary
    property var _summary: Fmt.seriesSummary([], false)
    signal startRequested(string bookId)  // open the next unfinished book (same path as a tile)
    signal orderToggled()
    // "Mark series as finished" / "Mark series as not finished": the host confirms (a dialog or a sheet naming the count) and acts.
    // `bookIds` are the volumes of the series in order, finished = the state wanted.
    signal markRequested(var bookIds, bool finished)
    property bool canMark: !!library && typeof library.markFinished === "function"
    readonly property var _ids: { var a = []; for (var i = 0; i < _summary.books.length; ++i) a.push(_summary.books[i].bookId); return a }

    readonly property int cover: compact ? 64 : 96
    readonly property int step: Math.round(cover * 0.3)
    readonly property int pad: compact ? 16 : 20
    readonly property string buttonText: _summary.allDone ? qsTr("Start again") : _summary.started ? qsTr("Continue") : qsTr("Start series")

    color: Theme.alternateBase
    radius: 8
    implicitHeight: body.implicitHeight + 2 * pad
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Series %1").arg(name)

    function rebuild() {
        var rows = [], n = reader.items.count
        for (var i = 0; i < n; ++i) {
            var m = reader.items.get(i).model
            if (Fmt.seriesName(m.series) !== name) continue
            rows.push({ bookId: m.bookId, title: m.title, author: m.author, series: m.series, durationSec: m.durationSec,
                        coverUrl: m.coverUrl, progress: m.progress, isFinished: m.isFinished,
                        hasEbook: m.hasEbook, hasAudio: m.hasAudio, ebookProgress: m.ebookProgress })
        }
        _summary = Fmt.seriesSummary(rows, descending)
    }
    onNameChanged: rebuild()
    onDescendingChanged: rebuild()
    DelegateModel {
        id: reader
        model: root.source ? root.source : root.library
        delegate: Item {}
        items.onChanged: root.rebuild()
    }
    // A pause, a finished mark or a pulled position changes roles without a reset: keep the banner (count, bar, Continue target) current
    Connections { target: root.library; ignoreUnknownSignals: true; function onDataChanged() { Qt.callLater(root.rebuild) } }

    RowLayout {
        id: body
        x: root.pad; y: root.pad
        width: parent.width - 2 * root.pad
        spacing: 16

        // fan of up to four covers, the first volume on top
        Item {
            id: fan
            Layout.alignment: Qt.AlignTop
            readonly property int shown: Math.max(1, root._summary.covers.length)
            Layout.preferredWidth: root.cover + (shown - 1) * root.step
            Layout.preferredHeight: root.cover
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("Covers of %1").arg(root.name)
            Repeater {
                model: root._summary.covers
                CoverImage {
                    required property int index
                    required property var modelData
                    x: index * root.step; width: root.cover; height: root.cover
                    z: -index
                    radius: 4
                    title: modelData.title; author: modelData.author; source: modelData.coverUrl
                    Accessible.ignored: true
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 4
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.name
                font.pointSize: Theme.basePt * (root.compact ? 1.3 : 1.7)
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                Accessible.role: Accessible.Heading
                Accessible.name: root.name
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                visible: text.length > 0
                text: root._summary.authors.join(", ")
                elide: Text.ElideRight
                color: Theme.secondaryText
            }
            Label {
                textFormat: Text.PlainText
                id: meta
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
                text: {
                    var s = root._summary, p = [Fmt.plural(s.count, qsTr("book"), qsTr("books"))]
                    if (s.sec > 0) p.push(Fmt.duration(s.sec))
                    if (s.ebooks > 0) p.push(Fmt.plural(s.ebooks, qsTr("ebook"), qsTr("ebooks")))
                    return p.join(" · ")
                }
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.topMargin: 4
                text: qsTr("%1 of %2 finished").arg(root._summary.finished).arg(root._summary.count)
                font.pointSize: Theme.smallPt
            }
            ThinProgress {
                Layout.fillWidth: true
                Layout.maximumWidth: 360
                thickness: 5
                value: root._summary.count > 0 ? root._summary.finished / root._summary.count : 0
                Accessible.name: qsTr("%1 of %2 books finished").arg(root._summary.finished).arg(root._summary.count)
            }
            Flow {
                Layout.fillWidth: true
                Layout.topMargin: 8
                spacing: 8
                PrimaryButton {
                    objectName: "seriesStart"
                    highlighted: true
                    text: root.buttonText // plain-ok: app-owned label
                    height: root.compact ? 48 : implicitHeight
                    enabled: root._summary.next !== null
                    Accessible.name: root._summary.next ? qsTr("%1: %2").arg(root.buttonText).arg(Fmt.cleanTitle(root._summary.next.title)) : root.buttonText
                    onClicked: if (root._summary.next) root.startRequested(root._summary.next.bookId)
                }
                Button {
                    objectName: "seriesOrder"
                    flat: true
                    height: root.compact ? 48 : implicitHeight
                    text: root.descending ? qsTr("Latest first") : qsTr("In order")
                    Accessible.name: root.descending ? qsTr("Volume order: latest first. Switch to series order") : qsTr("Volume order: series order. Switch to latest first")
                    onClicked: root.orderToggled()
                }
                Button {
                    objectName: "seriesMark"
                    flat: true
                    visible: root.canMark && root._summary.count > 0
                    height: root.compact ? 48 : implicitHeight
                    text: root._summary.allDone ? qsTr("Mark series as not finished") : qsTr("Mark series as finished")
                    Accessible.name: text
                    onClicked: root.markRequested(root._ids, !root._summary.allDone)
                }
            }
        }
    }
}
