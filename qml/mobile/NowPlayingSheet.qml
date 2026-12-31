// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt

// Now Playing on the phone (design 4.5). Top to bottom: collapse handle, cover (shrinks on short
// screens), title and chapter title, chapter scrubber, thin whole-book progress line, transport
// row, then speed / sleep / bookmark / chapters. Swipe down on the handle or cover closes;
// double tap on the left or right half of the cover skips back or forward.
// From 840 dp wide: cover and actions on the left, chapters and bookmarks on the right. A phone on its side is that wide
// but under ~520 dp tall: the two-column layout cannot fit its cover, scrubber, transport and actions in one column, so
// cover and title sit left and the controls right (chapters open as a sheet, like in portrait).
// The shell (MobileWindow) provides `win` with openSheet / showSnackbar / closeSheet; without it
// (tests, renders) the sheet falls back to a tiny local host so it still works on its own.
Rectangle {
    id: root
    property QtObject player
    property QtObject prefs
    property QtObject reader
    property QtObject library
    property QtObject downloads
    property QtObject session
    property QtObject cast            // the core's cast object (null where casting is not built in)
    property var win: null
    signal closeRequested()
    signal readAlongRequested()
    signal skipped(string text, bool onRight)   // double tap feedback

    color: Theme.base
    clip: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Now Playing")

    readonly property bool wide: width >= 840
    readonly property bool lowHeight: wide && height < 520          // a phone on its side
    readonly property bool sideChapters: wide && !lowHeight         // chapters and bookmarks live in a pane on the right
    readonly property QtObject p: prefs ? prefs : ownPrefs
    readonly property int gutter: Theme.gutter !== undefined ? Theme.gutter : 16
    readonly property bool hasWin: win !== null && win !== undefined
    readonly property bool readAlong: reader !== null && reader !== undefined && reader.available
    // the loaded title also has an ebook: the Read tile shows (Read Along needs a word map on top of that)
    readonly property bool hasEbook: !!library && !!player && player.hasBook && typeof library.hasEbook === "function" && library.hasEbook(player.bookId)
    function readEbook() {
        if (!hasEbook || !reader) return
        var id = player.bookId
        var eid = typeof library.ebookItemIdOf === "function" ? library.ebookItemIdOf(id) : id
        var fmt = (typeof library.ebookFormat === "function" && library.ebookFormat(id)) || "epub"
        if (hasWin && win.continuity && win.continuity.active) win.continuity.read(id, eid, fmt)
        else reader.openEbookItem(eid, fmt)
        if (hasWin && typeof win.openReader === "function") { win.openReader(false); closeRequested() }   // the reader sits below the sheets: step aside
    }
    // "Mark as finished / not finished" for the loaded title: the tile's caption lights up while it is finished
    property int _rev: 0
    readonly property bool canMark: !!library && !!player && player.hasBook && typeof library.markFinished === "function"
    readonly property bool bookFinished: { _rev; return canMark && typeof library.isFinishedBook === "function" && library.isFinishedBook(player.bookId) }
    Connections {
        target: root.library
        ignoreUnknownSignals: true
        function onDataChanged() { root._rev++ }
        function onModelReset() { root._rev++ }
        function onRowsInserted() { root._rev++ }
    }
    function toggleFinished() {
        if (!canMark) return
        var id = player.bookId, title = typeof library.titleOf === "function" ? library.titleOf(id) : player.title
        if (hasWin && win.finishedActions) win.finishedActions.toggle(id, title)
        else library.markFinished(id, !bookFinished)
    }
    // Cast (docs/cast-design.md): the button in the handle row opens the device picker; it shows while casting is available
    readonly property bool castAvailable: cast !== null && cast !== undefined && cast.available
    readonly property bool casting: castAvailable && cast.state === "connected"
    function openCast() { root.openSub(castSheetC, { player: root.player, prefs: root.p, cast: root.cast, win: root.win }) }
    function openSound() { root.openSub(eqSheetC, { player: root.player, prefs: root.p, win: root.win }) }
    // the name of the selected EQ preset, for the tile
    readonly property string eqName: {
        var l = player.eqPresets || []
        for (var i = 0; i < l.length; ++i) if (l[i].id === player.eqPreset) return l[i].name
        return ""
    }
    readonly property real dragThreshold: 96
    property real dragY: 0
    Prefs { id: ownPrefs }

    // ---- sub sheets and snackbar: through the shell when there is one ----------
    function openSub(comp, props) {
        if (hasWin && typeof win.openSheet === "function") { win.openSheet(comp, props); return }
        if (localItem) { localItem.destroy(); localItem = null }
        localItem = comp.createObject(panel, props)
        localItem.anchors.fill = panel
        localItem.anchors.topMargin = 16
        if (localItem.closeRequested) localItem.closeRequested.connect(function () { local.open = false })
        local.open = true
    }
    property Item localItem: null
    function closeSub() { local.open = false }
    function snack(text, action, cb) {
        if (hasWin && typeof win.showSnackbar === "function") { win.showSnackbar(text, action, cb); return }
        localSnack.text = text; localSnack.action = action; localSnack.cb = cb; localSnack.visible = true; snackTimer.restart()
    }
    function openChapters(tab, renameNear) {
        if (sideChapters) {
            side.tab = tab
            if (renameNear !== undefined && renameNear >= 0) side.renameNearest(renameNear)
        } else {
            openSub(chapterSheetC, { player: root.player, win: root.win, tab: tab, renameNear: renameNear === undefined ? -1 : renameNear })
        }
    }
    function addBookmark() {
        var pos = player.positionSec
        player.addBookmark()
        snack(qsTr("Bookmark added at %1").arg(Fmt.clock(pos)), qsTr("Rename"), function () { root.openChapters(1, pos) })
    }
    // double tap on the cover: left half back, right half forward
    function coverDoubleTap(x, w) {
        if (x < w / 2) { player.skip(-p.skipBack); skipped(qsTr("-%1 s").arg(p.skipBack), false) }
        else { player.skip(p.skipForward); skipped(qsTr("+%1 s").arg(p.skipForward), true) }
    }
    function finishDrag() {
        if (dragY > dragThreshold) closeRequested()
        dragY = 0
    }
    // the speed remembered for a book applies when it is loaded (inside the shell the window does it, whatever is open: R3U-30)
    Connections {
        target: root.player
        function onBookIdChanged() {
            if (!root.hasWin && root.player.bookId && root.p.rateFor(root.player.bookId) !== root.player.rate)
                root.player.setRate(root.p.rateFor(root.player.bookId))
        }
    }

    Component { id: speedSheetC; SpeedSheet {} }
    Component { id: sleepSheetC; SleepSheet {} }
    Component { id: eqSheetC; EqSheet {} }
    Component { id: castSheetC; CastSheet {} }
    Component { id: chapterSheetC; ChapterSheet {} }

    // ---- one tile of the action row --------------------------------------------
    component ActionTile: AbstractButton {
        id: tile
        property string glyph
        property string caption
        property string valueText          // shown instead of the glyph (the speed)
        property bool lit: false
        Layout.fillWidth: true
        Layout.preferredHeight: 64
        Layout.minimumWidth: 48
        focusPolicy: Qt.StrongFocus
        hoverEnabled: false
        Accessible.role: Accessible.Button
        Accessible.name: caption
        background: Rectangle {
            radius: 12
            color: tile.down ? Qt.alpha(Theme.text, 0.12) : "transparent"
        }
        contentItem: ColumnLayout {
            spacing: 2
            Item {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 28; Layout.preferredHeight: 26
                Glyph {
                    visible: tile.valueText.length === 0
                    anchors.centerIn: parent
                    width: 24; height: 24
                    name: tile.glyph
                    color: tile.lit ? Theme.highlight : Theme.text
                }
                Label {
                    textFormat: Text.PlainText
                    visible: tile.valueText.length > 0
                    anchors.centerIn: parent
                    text: tile.valueText
                    color: tile.lit ? Theme.highlight : Theme.text
                    font.weight: Font.DemiBold
                    font.features: { "tnum": 1 }
                }
            }
            Label {
                textFormat: Text.PlainText
                Layout.alignment: Qt.AlignHCenter
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                text: tile.caption
                elide: Text.ElideRight
                maximumLineCount: 1
                fontSizeMode: Text.HorizontalFit     // five tiles on 360 dp: shrink a long caption rather than clip it
                minimumPointSize: 7
                color: tile.lit ? Theme.highlight : Theme.secondaryText
                font.pointSize: Theme.smallPt
                font.features: { "tnum": 1 }
            }
        }
    }

    // ---- the pieces, shared by both layouts ------------------------------------
    // handle row: grabber in the middle, a close button for those who do not swipe
    component HandleRow: Item {
        implicitHeight: 48
        Rectangle {
            anchors.centerIn: parent
            width: 40; height: 4; radius: 2
            color: Theme.separator
        }
        GlyphButton {
            objectName: "castButton"
            visible: root.castAvailable
            anchors { left: parent.left; verticalCenter: parent.verticalCenter }
            touch: true
            glyph: "cast"; glyphSize: 22
            checkable: true; checked: root.casting      // lit while casting
            tip: root.casting ? qsTr("Casting to %1. Choose another device or stop casting").arg(root.cast.deviceName) : qsTr("Cast to a device")
            onClicked: root.openCast()
        }
        GlyphButton {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            touch: true
            glyph: "down"; glyphSize: 22
            tip: qsTr("Close Now Playing")
            onClicked: root.closeRequested()
        }
    }
    component CoverArea: Item {
        id: ca
        // the cover takes the space left over and stays square
        CoverImage {
            id: cover
            objectName: "cover"
            anchors.centerIn: parent
            width: Math.max(0, Math.min(parent.width, parent.height)); height: width
            title: root.player.title; author: root.player.author; source: root.player.coverUrl
            radius: 8
            TapHandler {
                id: tapper
                gesturePolicy: TapHandler.ReleaseWithinBounds
                // own double tap timing (wall clock, 350 ms): tapCount follows event timestamps
                property double lastTap: 0
                property real lastX: -1000
                onTapped: (point) => {
                    var now = Date.now()
                    if (now - lastTap < 350 && Math.abs(point.position.x - lastX) < 48) {
                        lastTap = 0
                        root.coverDoubleTap(point.position.x, cover.width)
                    } else { lastTap = now; lastX = point.position.x }
                }
            }
            Connections { target: root; function onSkipped(t, r) { flash.show(t, r) } }
            // short-lived "+30 s" mark on the half that was double tapped
            Label {
                id: flash
                property bool onRight: true
                function show(t, r) { text = t; onRight = r; opacity = 1; fade.restart() }
                visible: opacity > 0
                opacity: 0
                anchors.verticalCenter: parent.verticalCenter
                x: onRight ? parent.width * 0.75 - width / 2 : parent.width * 0.25 - width / 2
                padding: 10
                color: "white"
                font.weight: Font.DemiBold
                background: Rectangle { radius: height / 2; color: Qt.alpha("black", 0.6) }
                Accessible.ignored: true
                NumberAnimation on opacity { id: fade; running: false; from: 1; to: 0; duration: Theme.ms(700); easing.type: Easing.InQuad }
            }
        }
    }
    component TitleBlock: ColumnLayout {
        spacing: 2
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: Fmt.cleanTitle(root.player.title)
            font.pointSize: Theme.basePt * 1.45
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
        }
        Label {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.player.chapterTitle
            color: Theme.secondaryText
            wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
            horizontalAlignment: Text.AlignHCenter
        }
        Label {
            objectName: "castingLabel"
            visible: root.castAvailable && (root.cast.state !== "idle")
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: root.cast && root.cast.state === "connecting" ? qsTr("Connecting to %1...").arg(root.cast.deviceName)
                : root.cast && root.cast.state === "reconnecting" ? qsTr("Reconnecting to %1...").arg(root.cast.deviceName)
                : root.cast ? qsTr("Casting to %1").arg(root.cast.deviceName) : ""
            color: Theme.highlight
            elide: Text.ElideRight; maximumLineCount: 1
            horizontalAlignment: Text.AlignHCenter
            font.weight: Font.DemiBold
        }
    }
    // the whole-book bar: the same width as the chapter track above it, its own times underneath (quieter than the chapter's)
    component ProgressBlock: ColumnLayout {
        spacing: 2
        ThinProgress {
            objectName: "bookProgress"
            Layout.fillWidth: true
            value: root.player.durationSec > 0 ? root.player.positionSec / root.player.durationSec : 0
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Label {
                textFormat: Text.PlainText
                objectName: "bookElapsed"
                text: Fmt.clock(root.player.positionSec)
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt - 1
                font.features: { "tnum": 1 }
                Accessible.ignored: true
            }
            Label {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                text: qsTr("Book")
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt - 1
                font.capitalization: Font.AllUppercase
                font.letterSpacing: 0.6
                Accessible.ignored: true
            }
            Label {
                textFormat: Text.PlainText
                objectName: "bookRemaining"
                text: "-" + Fmt.clock(Math.max(0, root.player.durationSec - root.player.positionSec))
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt - 1
                font.features: { "tnum": 1 }
                Accessible.ignored: true
            }
        }
    }
    // The shell's snackbar rests at the bottom edge over Now Playing, which is exactly where the last action tile (Finished) sits:
    // a second tap on the tile would land on the notice's Undo button and silently revert the mark. The shell asks where the
    // actions start (in the coordinates of `item`) and keeps the notice above them.
    property var _actionRows: []
    function actionsTopIn(item) {
        for (var i = 0; i < _actionRows.length; ++i) {
            var r = _actionRows[i]
            if (r && r.visible && r.height > 0) return r.mapToItem(item, 0, 0).y
        }
        return -1
    }
    component ActionRow: ColumnLayout {
        id: actionRow
        spacing: 4
        Component.onCompleted: root._actionRows = root._actionRows.concat([actionRow])
        Component.onDestruction: root._actionRows = root._actionRows.filter(function (r) { return r !== actionRow })
        // the end of the book: "Up next in <series>: <title>". It is part of this column, so actionsTopIn() counts it and the
        // shell's notices ("Marked finished") rest above it instead of on top of it.
        UpNextPrompt { Layout.fillWidth: true; player: root.player; library: root.library }
        Button {
            visible: root.readAlong
            Layout.fillWidth: true
            Layout.preferredHeight: 48
            text: qsTr("Read Along")
            hoverEnabled: false
            Accessible.description: qsTr("Open the ebook and follow the audio")
            onClicked: { root.readAlongRequested(); if (root.hasWin && typeof root.win.openReader === "function") root.win.openReader(true) }
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 4
            ActionTile {
                id: speedTile
                objectName: "speedTile"
                valueText: (Math.round(root.player.rate * 100) / 100) + "×"
                caption: qsTr("Speed")
                lit: Math.abs(root.player.rate - 1) > 0.001
                Accessible.name: qsTr("Playback speed %1").arg(valueText)
                onClicked: root.openSub(speedSheetC, { player: root.player, prefs: root.p, win: root.win, cast: root.cast, soundOpener: root.openSound })
            }
            ActionTile {
                id: eqTile
                objectName: "eqTile"
                visible: root.player.eqSupported && !(readTile.visible && finishedTile.visible)   // 7 tiles would be under 48 dp wide; the speed sheet has a Sound row too
                glyph: "sliders"
                caption: root.player.eqPreset === "off" ? qsTr("Sound") : root.eqName
                lit: root.player.eqPreset !== "off"
                Accessible.name: root.player.eqPreset === "off" ? qsTr("Sound, equalizer off") : qsTr("Sound, %1 equalizer").arg(root.eqName)
                onClicked: root.openSound()
            }
            ActionTile {
                id: sleepTile
                objectName: "sleepTile"
                glyph: "moon"
                caption: root.player.sleepRemainingSec > 0 ? Fmt.clock(root.player.sleepRemainingSec) : qsTr("Sleep")
                lit: root.player.sleepRemainingSec > 0
                Accessible.name: root.player.sleepRemainingSec > 0 ? qsTr("Sleep timer, %1 left").arg(Fmt.clock(root.player.sleepRemainingSec)) : qsTr("Sleep timer")
                onClicked: root.openSub(sleepSheetC, { player: root.player, prefs: root.p, win: root.win })
            }
            ActionTile {
                id: bookmarkTile
                objectName: "bookmarkTile"
                glyph: "bookmark"
                caption: qsTr("Bookmark")
                Accessible.name: qsTr("Add bookmark at %1").arg(Fmt.clock(root.player.positionSec))
                onClicked: root.addBookmark()
            }
            ActionTile {
                id: chaptersTile
                objectName: "chaptersTile"
                glyph: "chapters"
                caption: qsTr("Chapters")
                Accessible.name: qsTr("Chapters and bookmarks")
                onClicked: root.openChapters(0)
            }
            ActionTile {
                id: readTile
                objectName: "readTile"
                visible: root.hasEbook
                glyph: "ebook"
                caption: qsTr("Read")
                Accessible.name: qsTr("Read the ebook")
                onClicked: root.readEbook()
            }
            ActionTile {
                id: finishedTile
                objectName: "finishedTile"
                visible: root.canMark
                glyph: "check"
                caption: qsTr("Finished")
                lit: root.bookFinished
                Accessible.name: root.bookFinished ? qsTr("Finished. Mark as not finished") : qsTr("Mark as finished")
                onClicked: root.toggleFinished()
            }
        }
    }
    component TransportRow: TransportControls {
        player: root.player
        continuity: root.win && root.win.continuity ? root.win.continuity : null
        touch: true
        chapterButtons: true
        playSize: 72
        skipBack: root.p.skipBack
        skipForward: root.p.skipForward
    }

    // ---- nothing loaded ----------------------------------------------------------
    EmptyState {
        anchors.fill: parent
        visible: !root.player.hasBook
        heading: qsTr("Nothing is playing")
        body: qsTr("Open a book from your library to start listening.")
    }

    // ---- compact and medium: one column ------------------------------------------
    Item {
        id: body
        visible: root.player.hasBook && !root.wide
        width: parent.width; height: parent.height
        y: root.dragY
        // a column of at most 480 dp, centred on a tablet in portrait
        ColumnLayout {
            anchors { top: parent.top; bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
            width: Math.min(parent.width, 480 + 2 * root.gutter)
            anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter
            anchors.bottomMargin: 8
            spacing: 10
            Item {                       // handle + cover: the swipe-down zone
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 96 + 48
                ColumnLayout {
                    anchors.fill: parent
                    anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter
                    spacing: 6
                    HandleRow { Layout.fillWidth: true }
                    CoverArea { Layout.fillWidth: true; Layout.fillHeight: true }
                }
                DragHandler {
                    target: null
                    xAxis.enabled: false
                    onTranslationChanged: root.dragY = Math.max(0, translation.y)
                    onActiveChanged: if (!active) root.finishDrag()
                }
            }
            TitleBlock { Layout.fillWidth: true; Layout.leftMargin: root.gutter; Layout.rightMargin: root.gutter }
            Scrubber {
                Layout.fillWidth: true
                Layout.topMargin: 4
                Layout.leftMargin: root.gutter - 12; Layout.rightMargin: root.gutter - 12
                player: root.player
                touch: true; chapterScale: true; caption: qsTr("Chapter")
                skipBack: root.p.skipBack; skipForward: root.p.skipForward
            }
            ProgressBlock { Layout.fillWidth: true; Layout.leftMargin: root.gutter; Layout.rightMargin: root.gutter }
            TransportRow { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 10 }
            ActionRow { Layout.fillWidth: true; Layout.leftMargin: root.gutter; Layout.rightMargin: root.gutter }
        }
    }

    // ---- expanded: cover and actions left, chapters right -----------------------
    Item {
        visible: root.player.hasBook && root.sideChapters
        width: parent.width; height: parent.height
        y: root.dragY
        RowLayout {
            anchors.fill: parent
            anchors.margins: root.gutter
            spacing: 32
            ColumnLayout {
                Layout.preferredWidth: Math.min(480, root.width * 0.46)
                Layout.maximumWidth: 520
                Layout.fillHeight: true
                spacing: 10
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 96 + 48
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 6
                        HandleRow { Layout.fillWidth: true }
                        CoverArea { Layout.fillWidth: true; Layout.fillHeight: true }
                    }
                    DragHandler {
                        target: null
                        xAxis.enabled: false
                        onTranslationChanged: root.dragY = Math.max(0, translation.y)
                        onActiveChanged: if (!active) root.finishDrag()
                    }
                }
                TitleBlock { Layout.fillWidth: true }
                Scrubber {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    player: root.player
                    touch: true; chapterScale: true; caption: qsTr("Chapter")
                    skipBack: root.p.skipBack; skipForward: root.p.skipForward
                }
                ProgressBlock { Layout.fillWidth: true; Layout.leftMargin: 12; Layout.rightMargin: 12 }
                TransportRow { Layout.alignment: Qt.AlignHCenter; Layout.topMargin: 10 }
                ActionRow { Layout.fillWidth: true }
            }
            ChapterSheet {
                id: side
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.topMargin: 48
                player: root.player
                embedded: true
            }
        }
    }

    // ---- phone on its side: cover and title left, the controls right ---------------
    Item {
        objectName: "landscapeBody"
        visible: root.player.hasBook && root.lowHeight
        width: parent.width; height: parent.height
        y: root.dragY
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: root.gutter; anchors.rightMargin: root.gutter
            anchors.topMargin: 4; anchors.bottomMargin: 4
            spacing: 24
            ColumnLayout {
                Layout.preferredWidth: parent.width * 0.4
                Layout.fillHeight: true
                spacing: 4
                Item {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 4
                        HandleRow { Layout.fillWidth: true }
                        CoverArea { Layout.fillWidth: true; Layout.fillHeight: true }
                    }
                    DragHandler {
                        target: null
                        xAxis.enabled: false
                        onTranslationChanged: root.dragY = Math.max(0, translation.y)
                        onActiveChanged: if (!active) root.finishDrag()
                    }
                }
                TitleBlock { Layout.fillWidth: true }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.alignment: Qt.AlignVCenter
                spacing: 6
                Item { Layout.fillHeight: true }
                Scrubber {
                    Layout.fillWidth: true
                    player: root.player
                    touch: true; chapterScale: true; caption: qsTr("Chapter")
                    skipBack: root.p.skipBack; skipForward: root.p.skipForward
                }
                ProgressBlock { Layout.fillWidth: true; Layout.leftMargin: 12; Layout.rightMargin: 12 }
                TransportRow { Layout.alignment: Qt.AlignHCenter }
                ActionRow { Layout.fillWidth: true }
                Item { Layout.fillHeight: true }
            }
        }
    }

    // ---- local fallbacks (no shell): sub sheet host and snackbar -----------------
    Item {
        id: local
        property bool open: false
        anchors.fill: parent
        visible: open
        z: 10
        Rectangle { anchors.fill: parent; color: Qt.alpha("black", 0.5)
            TapHandler { onTapped: local.open = false } }
        Rectangle {
            id: panel
            width: Math.min(parent.width, 520)
            anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter }
            height: Math.min(parent.height * 0.85, (root.localItem ? root.localItem.implicitHeight : 0) + 16)
            radius: 16
            color: Theme.window
            Rectangle { anchors { top: parent.top; topMargin: 6; horizontalCenter: parent.horizontalCenter } width: 36; height: 4; radius: 2; color: Theme.separator }
        }
    }
    Rectangle {
        id: localSnack
        property string text
        property string action
        property var cb
        visible: false
        z: 11
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
        height: 48; radius: 8
        color: Theme.text
        Label { textFormat: Text.PlainText; anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter } text: localSnack.text; color: Theme.base }
        Button {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            flat: true; text: localSnack.action; hoverEnabled: false // plain-ok: app-owned action label
            palette.buttonText: Qt.lighter(Theme.highlight, 1.6)
            onClicked: { localSnack.visible = false; if (localSnack.cb) localSnack.cb() }
        }
        Timer { id: snackTimer; interval: 5000; onTriggered: localSnack.visible = false }
    }
}
