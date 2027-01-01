// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt
import "Status.js" as St
import "../components/SignOutText.js" as SignOutText

// Settings (android-design.md 4.7): Account, Playback, Downloads, Reader, Ebook sync server (BookBridge), Battery, About.
// Rows are 56 dp and open a choice sheet or toggle in place; nothing here needs a hover or a right click.
// Playback and download settings are stored in Prefs and pushed to the backend by MobileWindow (applyBackendSettings), which
// applies them in the playback service; the battery row opens the system app-info page through `platform`.
Rectangle {
    id: root
    required property var library
    required property var player
    required property var session
    required property var downloads
    required property var reader
    required property var win
    color: Theme.window

    readonly property alias flick: scroller
    property string sourceUrl: ""             // set when the project has a public repository to link
    property string noticesText: ""
    function scrollToTop() { scroller.contentY = 0 }
    function sizeText(b) { return St.sizeText(b) }
    // Sync now (docs/sync.md): the state as one line; the row below starts a pass and, after an error, retries it
    property double nowMs: Date.now()
    Timer { interval: 15000; running: root.win.sync && root.visible; repeat: true; onTriggered: root.nowMs = Date.now() }
    readonly property string syncText: {
        const s = root.win.sync
        if (!s) return ""
        if (s.state === "syncing") return qsTr("Syncing…")
        if (s.state === "error") return qsTr("Sync failed: %1").arg(s.error)
        const t = s.lastSyncedMs
        if (t <= 0) return qsTr("Not synced since the app started.")
        const clock = Qt.formatTime(new Date(t), Locale.ShortFormat)
        return root.nowMs - t < 60000 ? qsTr("Synced just now (%1)").arg(clock) : qsTr("Last synced at %1").arg(clock)
    }
    function rateText(r) { return (Math.round(r * 100) / 100) + "×" }
    function loadNotices() {
        if (noticesText.length) return
        // read in C++ (AppInfo::thirdPartyNotices): Qt 6 refuses XMLHttpRequest GET on qrc: files
        let text = ""
        try { if (root.win.appInfo && root.win.appInfo.thirdPartyNotices) text = root.win.appInfo.thirdPartyNotices() } catch (e) { }
        noticesText = text.length ? text
            : qsTr("The third-party notices are not bundled in this build. See THIRD-PARTY-NOTICES.md in the source repository.")
    }
    readonly property string mitText: qsTr("MIT License\n\nPermission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:\n\nThe above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.\n\nTHE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.")

    // a choice sheet: options are [{text, value}]
    function choose(title, options, current, apply) {
        var s = win.openSheet(choiceC, { title: title, options: options, current: current })
        if (s) s.picked.connect(apply)
    }
    Component { id: choiceC; ChoiceSheet {} }
    Component { id: confirmC; ConfirmSheet {} }
    // Sign out: with changes still waiting on this phone the sheet offers "Sync now, then sign out" (sign out only once the
    // pass finished and nothing is left) next to a plain sign out that says what it loses.
    property bool signOutAfterSync: false
    property bool signOutSawBusy: false
    property string signOutNote: ""
    function startSignOut() {
        const s = root.win.sync
        if (s && s.refreshPending) s.refreshPending()
        const pending = s ? s.pendingCount : 0
        const sheet = root.win.openSheet(confirmC, {
            title: qsTr("Sign out of %1?").arg(root.session.serverUrl.replace(/^https?:\/\//, "")),
            message: SignOutText.body(pending),
            confirmText: pending > 0 ? SignOutText.syncAndSignOutText() : qsTr("Sign Out"),
            alternateText: pending > 0 ? SignOutText.signOutAnywayText() : "" })
        if (!sheet) return
        if (pending > 0) {
            sheet.confirmed.connect(function () {
                root.signOutNote = ""
                root.signOutAfterSync = true
                root.signOutSawBusy = s.state === "syncing"
                s.syncNow()
                root.signOutSawBusy = root.signOutSawBusy || s.state === "syncing"
                if (!root.signOutSawBusy && s.state === "error") { root.signOutAfterSync = false; root.signOutNote = SignOutText.failedText() }
            })
            sheet.alternate.connect(function () { root.session.logout() })
        } else {
            sheet.confirmed.connect(function () { root.session.logout() })
        }
    }
    Connections {
        target: root.win.sync
        enabled: root.signOutAfterSync
        function onChanged() {
            const s = root.win.sync
            if (s.state === "syncing") { root.signOutSawBusy = true; return }
            if (!root.signOutSawBusy && s.state !== "error") return
            root.signOutAfterSync = false
            if (s.state === "synced" && s.pendingCount === 0) root.session.logout()
            else root.signOutNote = SignOutText.failedText()
        }
    }
    Component {
        id: legalC
        Rectangle {
            id: legal
            property string heading
            property string body
            property bool markdown: false
            property var nav
            color: Theme.window
            TopBar { id: lbar; width: parent.width; title: legal.heading; showBack: true; onBackClicked: legal.nav.handleBack() }
            Flickable {
                anchors.top: lbar.bottom; anchors.bottom: parent.bottom; width: parent.width
                contentWidth: width
                contentHeight: txt.implicitHeight + 2 * Theme.gutter + Theme.safeBottom
                clip: true
                ScrollBar.vertical: ScrollBar {}
                Label {
                    id: txt
                    x: Theme.gutter; y: Theme.gutter
                    width: parent.width - 2 * Theme.gutter
                    wrapMode: Text.Wrap
                    textFormat: legal.markdown ? Text.MarkdownText : Text.PlainText
                    text: legal.body
                    font.pointSize: Theme.smallPt
                    color: Theme.text
                }
            }
        }
    }

    TopBar { id: bar; width: parent.width; title: qsTr("Settings") }

    Flickable {
        id: scroller
        anchors.top: bar.bottom
        anchors.bottom: parent.bottom
        width: parent.width
        contentWidth: width
        contentHeight: col.implicitHeight + 24
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}
        // keep a focused text field above the keyboard
        function ensureVisible(item) {
            var p = item.mapToItem(contentItem, 0, 0)
            var kb = Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle.height : 0
            var viewH = height - kb
            if (p.y < contentY) contentY = Math.max(0, p.y - 16)
            else if (p.y + item.height > contentY + viewH) contentY = p.y + item.height - viewH + 16
        }
        Accessible.role: Accessible.Pane
        Accessible.name: qsTr("Settings")

        ColumnLayout {
            id: col
            width: Math.min(scroller.width, 640)
            x: (scroller.width - width) / 2
            spacing: 0

            // -------------------------------------------------------------- building blocks
            component Section: Label {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                Layout.topMargin: 24; Layout.bottomMargin: 4
                font.weight: Font.DemiBold
                font.pointSize: Theme.smallPt
                color: Theme.highlight
                Accessible.role: Accessible.Heading
            }
            // label with an optional value or note; tappable when `tappable`
            component Row56: AbstractButton {
                id: r
                property string label
                property string value
                property string note
                property bool tappable: true
                property bool chevron: tappable
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(56, inner.implicitHeight + 16)
                Accessible.name: [label, value, note].filter(function (x) { return x.length }).join(", ")
                Accessible.role: tappable ? Accessible.Button : Accessible.StaticText
                background: Rectangle { color: r.down && r.tappable ? Theme.hover : "transparent"; border.width: r.visualFocus ? 2 : 0; border.color: Theme.highlight }
                contentItem: RowLayout {
                    id: inner
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: r.label; wrapMode: Text.Wrap; color: Theme.text; Accessible.ignored: true }
                        Label { textFormat: Text.PlainText; visible: r.value.length > 0; Layout.fillWidth: true; text: r.value; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                        Label { textFormat: Text.PlainText; visible: r.note.length > 0; Layout.fillWidth: true; text: r.note; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                    }
                    Glyph { visible: r.chevron; Layout.preferredWidth: 20; Layout.preferredHeight: 20; name: "chevron-right"; color: Theme.secondaryText }
                }
                leftPadding: Theme.gutter; rightPadding: Theme.gutter
            }
            component SwitchRow: AbstractButton {
                id: sr
                property string label
                property string note
                property bool on: false
                signal flipped(bool value)
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(56, sinner.implicitHeight + 16)
                leftPadding: Theme.gutter; rightPadding: Theme.gutter
                Accessible.name: sr.label + (sr.note.length ? ", " + sr.note : "")
                Accessible.role: Accessible.CheckBox
                Accessible.checkable: true
                Accessible.checked: sr.on
                Accessible.onToggleAction: sr.flipped(!sr.on)
                onClicked: sr.flipped(!sr.on)
                background: Rectangle { color: sr.down ? Theme.hover : "transparent"; border.width: sr.visualFocus ? 2 : 0; border.color: Theme.highlight }
                contentItem: RowLayout {
                    id: sinner
                    spacing: 12
                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2
                        Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: sr.label; wrapMode: Text.Wrap; color: Theme.text; Accessible.ignored: true }
                        Label { textFormat: Text.PlainText; visible: sr.note.length > 0; Layout.fillWidth: true; text: sr.note; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                    }
                    // drawn switch: track plus knob, and the position is also the knob side (not colour alone)
                    Rectangle {
                        Layout.preferredWidth: 52; Layout.preferredHeight: 32; radius: 16
                        color: sr.on ? Theme.highlight : Theme.separator
                        border.width: 2; border.color: sr.on ? Theme.highlight : Theme.secondaryText
                        Rectangle {
                            width: 22; height: 22; radius: 11
                            y: 5; x: sr.on ? 25 : 5
                            color: sr.on ? Theme.highlightedText : Theme.secondaryText
                            Behavior on x { NumberAnimation { duration: Theme.ms(100) } }
                        }
                    }
                }
            }
            component Hairline: Rectangle { Layout.fillWidth: true; Layout.leftMargin: Theme.gutter; Layout.preferredHeight: 1; color: Theme.separator }
            component Note: Label {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                Layout.topMargin: 4; Layout.bottomMargin: 8
                wrapMode: Text.Wrap
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }

            // -------------------------------------------------------------- account
            Section { text: qsTr("Account") }
            Row56 { label: qsTr("Server"); value: root.session ? root.session.serverUrl : ""; tappable: false }
            Hairline {}
            Row56 { label: qsTr("Signed in as"); value: root.session ? root.session.username : ""; tappable: false }
            Hairline {}
            Row56 {
                objectName: "signOutRow"
                label: qsTr("Sign Out")
                value: root.signOutAfterSync ? qsTr("Syncing, then signing out…") : ""
                note: root.signOutNote
                chevron: false
                enabled: !root.signOutAfterSync
                onClicked: root.startSignOut()
            }

            // -------------------------------------------------------------- sync
            Section { text: qsTr("Sync"); visible: !!root.win.sync }
            Row56 {
                objectName: "syncNowRow"
                visible: !!root.win.sync
                label: root.win.sync && root.win.sync.state === "error" ? qsTr("Retry sync") : qsTr("Sync now")
                value: root.syncText
                note: qsTr("Refreshes the library from the server, pulls your progress and sends any waiting on this phone. Pulling down on Home or Library does the same.")
                chevron: false
                enabled: !root.win.syncing
                onClicked: root.win.syncNow()
            }
            // Changes held for other accounts on this phone (they go out when that account signs in again).
            Repeater {
                model: root.win.sync && root.win.sync.heldQueues ? root.win.sync.heldQueues : []
                delegate: Label {
                    objectName: "heldQueueNote"
                    Layout.fillWidth: true
                    leftPadding: Theme.gutter; rightPadding: Theme.gutter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    color: Theme.secondaryText
                    text: SignOutText.heldText(modelData)
                }
            }

            // -------------------------------------------------------------- playback
            Section { text: qsTr("Playback") }
            Row56 {
                label: qsTr("Default speed"); value: root.rateText(root.win.prefs.defaultRate)
                onClicked: root.choose(qsTr("Default speed"), root.win.prefs.rates.map(function (r) { return { text: root.rateText(r), value: r } }),
                                       root.win.prefs.rates[root.win.prefs.nearestRate(root.win.prefs.defaultRate)], function (v) { root.win.prefs.defaultRate = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Skip back"); value: qsTr("%1 seconds").arg(root.win.prefs.skipBack)
                onClicked: root.choose(qsTr("Skip back"), root.win.prefs.skipChoices.map(function (s) { return { text: qsTr("%1 seconds").arg(s), value: s } }),
                                       root.win.prefs.skipBack, function (v) { root.win.prefs.skipBack = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Skip forward"); value: qsTr("%1 seconds").arg(root.win.prefs.skipForward)
                onClicked: root.choose(qsTr("Skip forward"), root.win.prefs.skipChoices.map(function (s) { return { text: qsTr("%1 seconds").arg(s), value: s } }),
                                       root.win.prefs.skipForward, function (v) { root.win.prefs.skipForward = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Default sleep timer")
                value: root.win.prefs.sleepMinutes === 0 ? qsTr("End of chapter") : qsTr("%1 minutes").arg(root.win.prefs.sleepMinutes)
                onClicked: root.choose(qsTr("Default sleep timer"), root.win.prefs.sleepChoices.map(function (m) { return { text: m === 0 ? qsTr("End of chapter") : qsTr("%1 minutes").arg(m), value: m } }),
                                       root.win.prefs.sleepMinutes, function (v) { root.win.prefs.sleepMinutes = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Next and previous buttons on headsets and cars")
                value: root.win.prefs.headsetButtons === "chapter" ? qsTr("Chapter") : qsTr("Skip")
                note: qsTr("Skip jumps by your skip times; Chapter goes to the next or previous chapter.")
                onClicked: root.choose(qsTr("Next and previous buttons"), [{ text: qsTr("Skip (default)"), value: "skip" }, { text: qsTr("Chapter"), value: "chapter" }],
                                       root.win.prefs.headsetButtons, function (v) { root.win.prefs.headsetButtons = v })
            }
            Hairline {}
            SwitchRow {
                label: qsTr("Pause when headphones are unplugged")
                on: root.win.prefs.pauseOnUnplug
                onFlipped: v => root.win.prefs.pauseOnUnplug = v
            }
            Hairline {}
            SwitchRow {
                objectName: "tapToSeekSwitch"
                label: qsTr("Tap the progress bar to seek")
                note: qsTr("Off: only dragging the handle moves the position, so a stray tap cannot lose your place. A big jump always offers Undo.")
                on: root.win.prefs.tapToSeek
                onFlipped: v => root.win.prefs.tapToSeek = v
            }
            Hairline {}
            SwitchRow {
                objectName: "serverMarkerSwitch"
                label: qsTr("Show where the server is on the progress bar")
                note: qsTr("A small amber flag where Audiobookshelf holds a different position for this book, for example after listening on another device. Tap it to jump there.")
                on: root.win.prefs.showServerMarker
                onFlipped: v => root.win.prefs.showServerMarker = v
            }
            Hairline {}
            SwitchRow {
                objectName: "reduceMotionSwitch"
                label: qsTr("Reduce motion")
                note: qsTr("Turns off the app's own animations: page slides, sheet fades and the progress easing. Android's system setting is not read yet.")
                on: root.win.prefs.reduceMotion
                onFlipped: v => root.win.prefs.reduceMotion = v
            }
            Hairline { visible: !!root.win.cross }
            SwitchRow {
                objectName: "continueSwitch"
                visible: !!root.win.cross
                label: qsTr("Continue between listening and reading")
                note: qsTr("Listen starts where you stopped reading, and Read opens where you stopped listening, whichever you used last. Needs the ebook sync server. Nothing moves while a book is playing.")
                on: root.win.cross ? root.win.cross.enabled : true
                onFlipped: v => { if (root.win.cross) root.win.cross.enabled = v }
            }

            // Sound: the audiobook EQ (docs/eq.md). Playback settings, so it sits inside the Playback group; hidden where
            // the output has no EQ (iOS until its processor lands).
            Hairline { visible: root.player.eqSupported }
            Label {
                visible: root.player.eqSupported
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                Layout.topMargin: 16; Layout.bottomMargin: 4
                textFormat: Text.PlainText
                text: qsTr("Sound")
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            EqPresetList {
                objectName: "soundPresets"
                visible: root.player.eqSupported
                Layout.fillWidth: true
                player: root.player
            }
            Note {
                visible: root.player.eqSupported
                text: qsTr("Applies to every book, also in the car. The presets are a starting point.")
            }

            // -------------------------------------------------------------- downloads
            Section { text: qsTr("Downloads") }
            SwitchRow {
                label: qsTr("Download over Wi-Fi only")
                note: qsTr("Downloads wait for Wi-Fi when you are on mobile data.")
                on: root.win.prefs.wifiOnly
                onFlipped: v => root.win.prefs.wifiOnly = v
            }
            Hairline {}
            Row56 {
                label: qsTr("Storage used")
                value: root.downloads ? qsTr("%1, %2").arg(Fmt.plural(root.downloads.count, qsTr("book"), qsTr("books"))).arg(root.sizeText(root.downloads.totalBytes))
                                      : qsTr("Not available in this version")
                tappable: false
            }
            Hairline {}
            Row56 {
                label: qsTr("Cache limit")
                readonly property int effectiveMB: root.downloads && root.downloads.cacheLimitMB > 0 ? root.downloads.cacheLimitMB : root.win.prefs.cacheLimitMB
                value: effectiveMB >= 1024 ? qsTr("%1 GB").arg(effectiveMB / 1024) : qsTr("%1 MB").arg(effectiveMB)
                note: root.downloads ? qsTr("%1 used. Cover images only; downloaded books are not part of it.").arg(root.sizeText(root.downloads.cacheBytes)) : ""
                tappable: root.downloads !== null
                onClicked: root.choose(qsTr("Cache limit"), root.win.prefs.cacheChoices.map(function (m) { return { text: m >= 1024 ? qsTr("%1 GB").arg(m / 1024) : qsTr("%1 MB").arg(m), value: m } }),
                                       root.win.prefs.cacheLimitMB, function (v) { root.win.prefs.cacheLimitMB = v; if (root.downloads) root.downloads.cacheLimitMB = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Clear Cache")
                chevron: false
                tappable: root.downloads !== null && root.downloads.cacheBytes > 0
                onClicked: { root.downloads.clearCache(); root.win.showSnackbar(qsTr("Cache cleared"), "", null) }
            }

            // -------------------------------------------------------------- reader
            Section { text: qsTr("Reader") }
            SwitchRow {
                label: qsTr("Highlight the sentence being read")
                on: root.reader !== null && root.reader.highlight === true
                enabled: root.reader !== null
                onFlipped: v => { if (root.reader) root.reader.highlight = v }
            }
            Hairline {}
            Row56 {
                label: qsTr("Font size")
                value: root.reader ? qsTr("%1 pt").arg(Math.round(root.reader.fontSize)) : ""
                tappable: root.reader !== null
                onClicked: root.choose(qsTr("Font size"), [10, 11, 12, 13, 14, 16, 18, 20, 24, 28].map(function (n) { return { text: qsTr("%1 pt").arg(n), value: n } }), Math.round(root.reader.fontSize), function (v) { root.reader.fontSize = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Typeface")
                value: root.reader ? (root.reader.fontFamily === "sans" ? qsTr("Sans") : qsTr("Serif")) : ""
                tappable: root.reader !== null
                onClicked: root.choose(qsTr("Typeface"), [{ text: qsTr("Serif"), value: "serif" }, { text: qsTr("Sans"), value: "sans" }], root.reader.fontFamily, function (v) { root.reader.fontFamily = v })
            }
            Hairline {}
            Row56 {
                label: qsTr("Reader theme")
                value: root.reader ? ({ auto: qsTr("Auto"), light: qsTr("Light"), sepia: qsTr("Sepia"), dark: qsTr("Dark") })[root.reader.theme] : ""
                tappable: root.reader !== null
                onClicked: root.choose(qsTr("Reader theme"), [{ text: qsTr("Auto (follows the app)"), value: "auto" }, { text: qsTr("Light"), value: "light" }, { text: qsTr("Sepia"), value: "sepia" }, { text: qsTr("Dark"), value: "dark" }], root.reader.theme, function (v) { root.reader.theme = v })
            }
            Hairline {}
            SwitchRow {
                label: qsTr("Keep screen on while reading")
                note: qsTr("During Read Along and Listen. Plain reading uses the system timeout.")
                on: root.win.prefs.readerKeepScreenOn
                onFlipped: v => root.win.prefs.readerKeepScreenOn = v
            }

            // -------------------------------------------------------------- remote access
            Section { text: qsTr("Remote access") }
            RemoteAccessForm {
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                session: root.session
                serverText: root.session ? root.session.serverUrl : ""
                touch: true
            }
            Section { text: qsTr("Devices"); visible: devices.visible }
            DevicesPanel {
                id: devices
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                session: root.session
                touch: true
            }

            // -------------------------------------------------------------- ebook sync
            Section { text: qsTr("Ebook sync server (BookBridge)"); visible: root.reader !== null }
            ColumnLayout {
                id: bbCol
                visible: root.reader !== null
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                spacing: 10
                // The server set the ebook sync login up (an invite, or Refetch): no empty password fields; the manual fields stay one tap away.
                property bool manual: false
                readonly property bool managed: root.reader !== null && root.reader.managedByServer === true && !manual
                readonly property var cred: { try { return JSON.parse(root.session ? root.session.gatewayJson || "{}" : "{}").cred || null } catch (e) { return null } }
                ColumnLayout {
                    objectName: "bbManaged"
                    visible: bbCol.managed
                    Layout.fillWidth: true; spacing: 8
                    Label {
                        textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.text; font.weight: Font.DemiBold
                        text: qsTr("Set up by your server")
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText; font.pointSize: Theme.smallPt
                        text: qsTr("Ebook sync uses the login your server made for %1 at %2. Nothing to type.").arg(root.reader ? root.reader.user : "").arg(root.reader ? root.reader.serverUrl : "")
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        Button {
                            objectName: "bbRefetch"
                            text: bbCol.cred && bbCol.cred.busy ? qsTr("Fetching…") : qsTr("Refetch")
                            height: Theme.touchMin
                            enabled: !(bbCol.cred && bbCol.cred.busy) && root.session !== null
                            onClicked: root.session.gatewayRefetchCredentials()
                            Accessible.name: qsTr("Refetch the ebook sync login from your server")
                        }
                        Button {
                            objectName: "bbManual"
                            text: qsTr("Use my own settings"); height: Theme.touchMin
                            onClicked: bbCol.manual = true
                            Accessible.name: qsTr("Use my own ebook sync settings instead of the server's")
                        }
                    }
                    Label {
                        objectName: "bbRefetchMessage"
                        textFormat: Text.PlainText
                        visible: text.length > 0
                        Layout.fillWidth: true; wrapMode: Text.Wrap; font.pointSize: Theme.smallPt
                        color: bbCol.cred && bbCol.cred.ok ? Theme.secondaryText : Theme.error
                        text: bbCol.cred ? (bbCol.cred.message || "") : ""
                    }
                }
                TextField {
                    id: bbUrl
                    visible: !bbCol.managed
                    Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
                    text: root.reader ? root.reader.serverUrl : ""
                    placeholderText: qsTr("https://host:5758/koreader")
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onActiveFocusChanged: if (activeFocus) scroller.ensureVisible(bbUrl)
                    Accessible.name: qsTr("Ebook sync server address")
                }
                PlainHttpWarning { visible: !bbCol.managed; address: bbUrl.text; touch: true }
                TextField {
                    id: bbUser
                    visible: !bbCol.managed
                    Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
                    text: root.reader ? root.reader.user : ""
                    placeholderText: qsTr("User name")
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                    onActiveFocusChanged: if (activeFocus) scroller.ensureVisible(bbUser)
                    Accessible.name: qsTr("Ebook sync user name")
                }
                TextField {
                    id: bbPass
                    visible: !bbCol.managed
                    Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
                    echoMode: TextInput.Password
                    placeholderText: root.reader && root.reader.configured ? qsTr("Password (unchanged)") : qsTr("Password")
                    onActiveFocusChanged: if (activeFocus) scroller.ensureVisible(bbPass)
                    Accessible.name: qsTr("Ebook sync password")
                }
                Label {
                    textFormat: Text.PlainText
                    visible: !bbCol.managed
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                    text: qsTr("Leave empty to keep the reader off. The password is kept in the system keystore, never in a settings file.")
                }
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Button {
                        visible: !bbCol.managed
                        text: qsTr("Save"); height: Theme.touchMin
                        onClicked: { root.reader.saveServer(bbUrl.text, bbUser.text, bbPass.text); bbPass.text = ""; bbCol.manual = false }
                        Accessible.name: qsTr("Save ebook sync settings")
                    }
                    Button {
                        visible: !bbCol.managed
                        text: qsTr("Test Connection"); height: Theme.touchMin
                        enabled: root.reader !== null && root.reader.configured
                        onClicked: root.reader.testConnection()
                        Accessible.name: qsTr("Test the ebook sync connection")
                    }
                    Button {
                        text: qsTr("Remove"); height: Theme.touchMin
                        enabled: root.reader !== null && root.reader.configured
                        onClicked: { root.reader.clearServer(); bbUrl.text = ""; bbUser.text = ""; bbPass.text = ""; bbCol.manual = false }
                        Accessible.name: qsTr("Remove the ebook sync server")
                    }
                }
                Label {
                    textFormat: Text.PlainText
                    visible: text.length > 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: root.reader ? root.reader.connectionStatus : ""
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                }
            }

            // -------------------------------------------------------------- battery
            Section { text: qsTr("Notifications"); visible: Qt.platform.os === "android" }
            Row56 {
                id: notifRow
                visible: Qt.platform.os === "android"
                readonly property bool available: root.win.platform !== null && typeof root.win.platform.openNotificationSettings === "function"
                property bool enabledNow: false
                function reread() { enabledNow = available && root.win.platform.notificationsEnabled() }
                Component.onCompleted: reread()
                Connections {
                    target: Qt.application
                    function onStateChanged() { if (Qt.application.state === Qt.ApplicationActive) notifRow.reread() }
                }
                label: qsTr("Playback and download notifications")
                value: !available ? "" : (enabledNow ? qsTr("On") : qsTr("Off"))
                note: !available ? qsTr("Only available on Android.")
                    : (enabledNow ? qsTr("Tap to open the system notification settings for Oriel.")
                                  : qsTr("Without them you cannot pause from the lock screen or see download progress. Tap to turn them on in the system settings."))
                tappable: available
                chevron: available
                onClicked: root.win.platform.openNotificationSettings()
            }

            Section { text: qsTr("Battery"); visible: Qt.platform.os !== "ios" }   // Android wording; iOS has no per-app battery switch
            Note {
                visible: Qt.platform.os !== "ios"
                Layout.topMargin: 8
                text: qsTr("Some phones stop apps that play in the background, which cuts a book off. If that happens, open the system settings for Oriel, choose Battery and set it to Unrestricted (the wording differs by maker).")
            }
            Row56 {
                visible: Qt.platform.os !== "ios"
                readonly property bool available: root.win.platform !== null && root.win.platform.canOpenAppInfo === true
                label: qsTr("Open system settings for Oriel")
                note: available ? "" : qsTr("Only available on Android.")
                tappable: available
                chevron: available
                onClicked: root.win.platform.openAppInfo()
            }

            // -------------------------------------------------------------- updates (docs/updates.md)
            readonly property QtObject upd: root.win.updater ? root.win.updater : noUpdater
            QtObject {
                id: noUpdater
                readonly property bool supported: false
                readonly property bool installVisible: false
                readonly property bool canUpdate: false
                readonly property bool busy: false
                readonly property bool restartPending: false
                readonly property string state: "idle"
                readonly property string message: ""
                readonly property string notes: ""
                readonly property string actionText: ""
                readonly property double progress: 0
                property bool includePrereleases: false
                function checkNow() {}
                function update() {}
                function cancel() {}
                function restart() {}
            }
            Section { text: qsTr("Updates"); visible: col.upd.supported }
            SwitchRow {
                objectName: "checkUpdatesSwitch"
                visible: col.upd.supported
                label: qsTr("Check for updates on start")
                note: qsTr("Contacts github.com (api.github.com, and its download hosts when you tap Update). It is the only built-in network address in Oriel, it is used for nothing else, and nothing is sent but the request itself.")
                on: root.win.prefs.checkUpdates
                onFlipped: v => root.win.prefs.checkUpdates = v
            }
            Hairline { visible: col.upd.supported }
            SwitchRow {
                objectName: "includePrereleasesSwitch"
                visible: col.upd.supported
                label: qsTr("Include release candidates")
                note: qsTr("Also offers test builds (release candidates). They may be less stable. Off by default.")
                on: col.upd.includePrereleases
                onFlipped: v => col.upd.includePrereleases = v
            }
            Hairline { visible: col.upd.supported }
            Row56 {
                objectName: "checkNowRow"
                visible: col.upd.supported
                label: qsTr("Check now")
                value: col.upd.message
                note: col.upd.canUpdate ? col.upd.notes : ""
                enabled: !col.upd.busy
                chevron: false
                onClicked: col.upd.checkNow()
            }
            ProgressBar {
                objectName: "updateProgress"
                visible: col.upd.supported && col.upd.state === "downloading"
                Layout.fillWidth: true
                Layout.leftMargin: Theme.gutter; Layout.rightMargin: Theme.gutter
                from: 0; to: 1
                value: col.upd.progress
                Accessible.name: qsTr("Download progress")
            }
            Hairline { visible: col.upd.supported && (col.upd.canUpdate || col.upd.state === "downloading" || col.upd.restartPending) }
            Row56 {
                objectName: "updateRow"
                visible: col.upd.supported && col.upd.installVisible && col.upd.canUpdate
                label: col.upd.actionText
                note: col.upd.actionText === qsTr("Update") ? qsTr("Downloads Oriel %1 and checks it against the published checksum. If the check fails, nothing is installed. Nothing is ever installed without you pressing this.").arg(col.upd.latestVersion) : qsTr("Opens the release page in your browser.")
                enabled: !col.upd.busy
                chevron: false
                onClicked: col.upd.update()
            }
            Row56 {
                objectName: "updateCancelRow"
                visible: col.upd.supported && col.upd.state === "downloading"
                label: qsTr("Cancel the download")
                chevron: false
                onClicked: col.upd.cancel()
            }
            Row56 {
                objectName: "updateRestartRow"
                visible: col.upd.supported && col.upd.restartPending
                label: qsTr("Restart now")
                chevron: false
                onClicked: col.upd.restart()
            }

            // -------------------------------------------------------------- about
            Section { text: qsTr("About Oriel") }
            Row56 {
                // appInfo (abp::AppInfo, via the window): "Oriel 0.2.0", the build id below it, a tap copies both
                readonly property QtObject info: root.win.appInfo
                label: qsTr("Version")
                value: info ? info.displayName : qsTr("Oriel (development build)")
                note: info ? (info.buildId.length ? qsTr("Build %1. Tap to copy.").arg(info.buildId) : qsTr("Release build. Tap to copy.")) : ""
                tappable: info !== null
                chevron: false
                onClicked: { versionClip.text = info.copyText; versionClip.selectAll(); versionClip.copy() }
                TextEdit { id: versionClip; visible: false }
            }
            Hairline {}
            Row56 {
                readonly property bool available: root.win.platform !== null && root.win.platform.canShareLog === true
                visible: available
                label: qsTr("Share log")
                note: qsTr("Playback and connection events of the last days, for a bug report. Passwords and tokens are removed; web addresses are cut to the host name.")
                chevron: true
                onClicked: root.win.platform.shareLog()
            }
            Hairline { visible: root.win.platform !== null && root.win.platform.canShareLog === true }
            Row56 {
                label: qsTr("Licence")
                value: qsTr("MIT License")
                note: qsTr("Free software. No telemetry. Network traffic goes to your own server, plus github.com for the update check, which you can switch off.")
                onClicked: root.win.currentStack.push(legalC, { heading: qsTr("MIT License"), body: root.mitText, nav: root.win })
            }
            Hairline {}
            Row56 {
                label: qsTr("Third-party licences")
                onClicked: { root.loadNotices(); root.win.currentStack.push(legalC, { heading: qsTr("Third-party licences"), body: root.noticesText, markdown: true, nav: root.win }) }
            }
            Hairline {}
            Row56 {
                visible: root.sourceUrl.length > 0
                label: qsTr("Source code"); value: root.sourceUrl
                onClicked: Qt.openUrlExternally(root.sourceUrl)
            }
            Note {
                Layout.topMargin: 12
                text: qsTr("Oriel is an independent, unofficial client for Audiobookshelf servers. It is not affiliated with, endorsed by or sponsored by the Audiobookshelf project.")
            }
            Item { Layout.preferredHeight: 8 }
        }
    }
}
