// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components"
import "../components/Fmt.js" as Fmt
import "../components/SignOutText.js" as SignOutText

// Settings page. Preferences live in `prefs` (components/Prefs.qml); the
// account comes from `session`; storage numbers from the optional `downloads`.
Rectangle {
    id: root
    property QtObject session
    property QtObject player
    property QtObject prefs
    property QtObject downloads
    property QtObject reader               // ebook reader controller; null hides its settings
    property QtObject sync                 // SyncNow (state, lastSyncedMs, error, syncNow()); null hides the control
    property QtObject cross                // continue between listening and reading; null hides its setting
    property QtObject updater              // UpdateChecker (docs/updates.md); null, or supported === false, hides the Updates section
    readonly property QtObject upd: updater ? updater : noUpdater   // never null, so the bindings of the hidden section stay valid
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
    property QtObject info: typeof appInfo !== "undefined" ? appInfo : null   // abp::AppInfo (version); tests inject MockAppInfo
    color: Theme.base
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Settings")

    // Sign out with changes waiting: sync first, then sign out once the pass is done and nothing is left.
    property bool signOutAfterSync: false
    property bool signOutSawBusy: false
    property bool signOutFailed: false
    function signOutWhenSynced() {
        signOutFailed = false
        signOutAfterSync = true
        signOutSawBusy = sync.state === "syncing"
        sync.syncNow()
        signOutSawBusy = signOutSawBusy || sync.state === "syncing"
        // syncNow() refused to start ("Sign in to sync.", not the writer): there is no pass to wait for
        if (!signOutSawBusy && sync.state === "error") { signOutAfterSync = false; signOutFailed = true }
    }

    readonly property bool narrow: width < 560
    // THIRD-PARTY-NOTICES.md is compiled in as qrc:/legal/THIRD-PARTY-NOTICES.md (top-level CMakeLists.txt).
    property string noticesText: ""
    function loadNotices() {
        if (noticesText.length) return
        // read in C++ (AppInfo::thirdPartyNotices): Qt 6 refuses XMLHttpRequest GET on qrc: files
        let text = ""
        try { if (root.info && root.info.thirdPartyNotices) text = root.info.thirdPartyNotices() } catch (e) { }
        noticesText = text.length ? text
            : qsTr("The third-party notices are not bundled in this build. See THIRD-PARTY-NOTICES.md in the source repository.")
    }
    readonly property string mitText: qsTr("MIT License\n\nPermission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:\n\nThe above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.\n\nTHE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.")

    function sizeText(bytes) {
        if (bytes >= 1073741824) return (bytes / 1073741824).toFixed(1) + " GB"
        return Math.round(bytes / 1048576) + " MB"
    }
    // Sync now: "Synced just now (14:32)" for a minute, then "Last synced 14:32"; a clock tick keeps it current.
    property double nowMs: Date.now()
    Timer { interval: 15000; running: root.sync !== null && root.visible; repeat: true; onTriggered: root.nowMs = Date.now() }
    readonly property string syncText: {
        if (!root.sync) return ""
        const st = root.sync.state
        if (st === "syncing") return qsTr("Syncing…")
        if (st === "error") return qsTr("Sync failed: %1").arg(root.sync.error)
        const t = root.sync.lastSyncedMs
        if (t <= 0) return qsTr("Not synced since the app started.")
        const clock = Qt.formatTime(new Date(t), Locale.ShortFormat)
        return root.nowMs - t < 60000 ? qsTr("Synced just now (%1)").arg(clock) : qsTr("Last synced at %1").arg(clock)
    }
    function rateText(r) { return (Math.round(r * 100) / 100) + "×" }

    ScrollView {
        anchors.fill: parent
        contentWidth: availableWidth
        ColumnLayout {
            id: col
            width: Math.min(580, root.width - 48)
            x: Math.max(24, (root.width - width) / 2)
            spacing: 10

            component Section: ColumnLayout {
                property alias title: heading.text
                Layout.fillWidth: true
                Layout.topMargin: 14
                spacing: 12
                Label {
                    id: heading
                    Layout.fillWidth: true
                    font.bold: true
                    color: Theme.secondaryText
                    font.pointSize: Theme.smallPt
                    Accessible.role: Accessible.Heading
                }
                Rectangle { Layout.fillWidth: true; Layout.preferredHeight: 1; color: Theme.separator; Layout.topMargin: -6 }
            }
            // label on the left (right aligned, like a native form), control on the right
            component FormRow: GridLayout {
                id: r
                property string label
                default property alias content: holder.data
                Layout.fillWidth: true
                columns: root.narrow ? 1 : 2
                columnSpacing: 16
                rowSpacing: 4
                Label {
                    textFormat: Text.PlainText
                    Layout.preferredWidth: root.narrow ? -1 : 150
                    Layout.alignment: Qt.AlignTop | (root.narrow ? Qt.AlignLeft : Qt.AlignRight)
                    Layout.topMargin: 6
                    text: r.label
                    color: Theme.secondaryText
                    horizontalAlignment: root.narrow ? Text.AlignLeft : Text.AlignRight
                    visible: r.label.length > 0 || !root.narrow
                    Accessible.ignored: true
                }
                ColumnLayout { id: holder; Layout.fillWidth: true; spacing: 6 }
            }
            component Note: Label {
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: Theme.secondaryText
                font.pointSize: Theme.smallPt
            }

            Item { Layout.preferredHeight: 6 }
            // ------------------------------------------------------ account
            Section { title: qsTr("Account") }
            FormRow {
                label: qsTr("Server")
                Label { textFormat: Text.PlainText; Layout.fillWidth: true; Layout.topMargin: 6; text: root.session.serverUrl; elide: Text.ElideMiddle }
            }
            FormRow {
                label: qsTr("Signed in as")
                Label { textFormat: Text.PlainText; Layout.topMargin: 6; text: root.session.username }
            }
            FormRow {
                label: ""
                Button {
                    text: qsTr("Sign Out…")
                    objectName: "signOutButton"
                    onClicked: { if (root.sync && root.sync.refreshPending) root.sync.refreshPending(); root.signOutFailed = false; signOut.open() }
                    Accessible.name: qsTr("Sign out")
                }
            }
            Dialog {
                id: signOut
                objectName: "signOutDialog"
                parent: Overlay.overlay
                anchors.centerIn: parent
                modal: true
                readonly property int pending: root.sync ? root.sync.pendingCount : 0
                title: qsTr("Sign out of %1?").arg(root.session.serverUrl.replace(/^https?:\/\//, ""))
                // the server address is typed by the user or handed over by a link: show it as plain text
                header: Label { text: signOut.title; textFormat: Text.PlainText; elide: Text.ElideRight; padding: 12; font.bold: true; font.pointSize: Theme.basePt * 1.1; visible: text.length > 0 }
                // Same words as the phone sheet. With changes still waiting, the default action syncs first.
                footer: DialogButtonBox {
                    Button {
                        objectName: "signOutSyncFirst"
                        visible: signOut.pending > 0
                        enabled: !root.signOutAfterSync
                        text: SignOutText.syncAndSignOutText() // plain-ok: app-owned string
                        highlighted: true
                        DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                        onClicked: root.signOutWhenSynced()
                    }
                    Button {
                        objectName: "signOutNow"
                        enabled: !root.signOutAfterSync
                        text: signOut.pending > 0 ? SignOutText.signOutAnywayText() : qsTr("Sign Out")
                        highlighted: signOut.pending === 0
                        DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
                    }
                    Button { text: qsTr("Cancel"); DialogButtonBox.buttonRole: DialogButtonBox.RejectRole }
                }
                onAccepted: root.session.logout()
                // Cancel (or Escape, or a click outside) while "Sync now, then sign out" runs must really cancel:
                // the sync itself finishes, but nobody is signed out because of it.
                onClosed: root.signOutAfterSync = false
                onAboutToShow: root.signOutAfterSync = false
                ColumnLayout {
                    width: 320
                    spacing: 8
                    Label { textFormat: Text.PlainText; objectName: "signOutBody"; Layout.fillWidth: true; wrapMode: Text.Wrap; text: SignOutText.body(signOut.pending) }
                    Label { textFormat: Text.PlainText; objectName: "signOutStatus"; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText
                            visible: root.signOutAfterSync || root.signOutFailed
                            text: root.signOutAfterSync ? qsTr("Syncing…") : SignOutText.failedText() }
                }
            }
            Connections {
                target: root.sync
                enabled: root.signOutAfterSync
                function onChanged() {
                    if (root.sync.state === "syncing") { root.signOutSawBusy = true; return }
                    if (!root.signOutSawBusy && root.sync.state !== "error") return
                    root.signOutAfterSync = false
                    if (root.sync.state === "synced" && root.sync.pendingCount === 0) { signOut.close(); root.session.logout() }
                    else root.signOutFailed = true
                }
            }

            // ----------------------------------------------------- sync
            Section { title: qsTr("Sync"); visible: root.sync !== null }
            FormRow {
                visible: root.sync !== null
                label: qsTr("Server")
                RowLayout {
                    spacing: 10
                    Button {
                        objectName: "syncNowButton"
                        text: qsTr("Sync Now")
                        enabled: root.sync !== null && !root.sync.busy
                        onClicked: root.sync.syncNow()
                        Accessible.name: root.sync && root.sync.busy ? qsTr("Syncing with the server") : qsTr("Sync now with the server")
                        Accessible.description: qsTr("Refreshes the library, pulls your progress and sends progress waiting on this device")
                    }
                    Button {
                        objectName: "syncRetryButton"
                        visible: root.sync !== null && root.sync.state === "error"
                        text: qsTr("Retry")
                        onClicked: root.sync.syncNow()
                        Accessible.name: qsTr("Retry sync")
                    }
                }
                // always one line tall (a reserved row), so the text changing never moves what is below
                Label {
                    textFormat: Text.PlainText
                    id: syncLabel
                    objectName: "syncStatus"
                    Layout.fillWidth: true
                    Layout.minimumHeight: fontMetrics.height * 2
                    verticalAlignment: Text.AlignTop
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    text: root.syncText
                    color: root.sync && root.sync.state === "error" ? Theme.error : Theme.secondaryText
                    font.pointSize: Theme.smallPt
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                    FontMetrics { id: fontMetrics; font: syncLabel.font }
                }
                Repeater {
                    model: root.sync && root.sync.heldQueues ? root.sync.heldQueues : []
                    delegate: Label {
                        objectName: "heldQueueNote"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: Theme.secondaryText
                        font.pointSize: Theme.smallPt
                        text: SignOutText.heldText(modelData)
                    }
                }
                Note { text: qsTr("Refreshes the library from the server, pulls your progress and sends any waiting here. Ctrl+R (Cmd+R on macOS) or F5 does the same from anywhere.") }
            }

            // ----------------------------------------------------- playback
            Section { title: qsTr("Playback") }
            FormRow {
                label: qsTr("Default speed")
                ComboBox {
                    model: root.prefs.rates.map(function (r) { return root.rateText(r) })
                    currentIndex: root.prefs.nearestRate(root.prefs.defaultRate)
                    onActivated: i => root.prefs.defaultRate = root.prefs.rates[i]
                    Accessible.name: qsTr("Default playback speed")
                }
                Note { text: qsTr("Used when you open a book from the library.") }
            }
            FormRow {
                label: qsTr("Skip back")
                ComboBox {
                    model: root.prefs.skipChoices.map(function (s) { return qsTr("%1 seconds").arg(s) })
                    currentIndex: Math.max(0, root.prefs.skipChoices.indexOf(root.prefs.skipBack))
                    onActivated: i => root.prefs.skipBack = root.prefs.skipChoices[i]
                    Accessible.name: qsTr("Skip back interval")
                }
            }
            FormRow {
                label: qsTr("Skip forward")
                ComboBox {
                    model: root.prefs.skipChoices.map(function (s) { return qsTr("%1 seconds").arg(s) })
                    currentIndex: Math.max(0, root.prefs.skipChoices.indexOf(root.prefs.skipForward))
                    onActivated: i => root.prefs.skipForward = root.prefs.skipChoices[i]
                    Accessible.name: qsTr("Skip forward interval")
                }
            }
            FormRow {
                label: qsTr("Sleep timer")
                ComboBox {
                    model: root.prefs.sleepChoices.map(function (m) { return m === 0 ? qsTr("End of chapter") : qsTr("%1 minutes").arg(m) })
                    currentIndex: Math.max(0, root.prefs.sleepChoices.indexOf(root.prefs.sleepMinutes))
                    onActivated: i => root.prefs.sleepMinutes = root.prefs.sleepChoices[i]
                    Accessible.name: qsTr("Default sleep timer")
                }
                Note { text: qsTr("What Ctrl+T starts. The sleep menu in the playback bar offers the others.") }
            }
            FormRow {
                label: qsTr("Seeking")
                CheckBox {
                    objectName: "tapToSeekSwitch"
                    text: qsTr("Click the progress bar to seek")
                    checked: root.prefs.tapToSeek
                    onToggled: root.prefs.tapToSeek = checked
                    Accessible.name: qsTr("Click the progress bar to seek")
                }
                Note { text: qsTr("Off: only dragging the handle moves the position, so a stray click cannot lose your place. A big jump always offers Undo.") }
            }
            FormRow {
                label: qsTr("Server position")
                CheckBox {
                    objectName: "serverMarkerSwitch"
                    text: qsTr("Show where the server is on the progress bar")
                    checked: root.prefs.showServerMarker
                    onToggled: root.prefs.showServerMarker = checked
                    Accessible.name: qsTr("Show where the server is on the progress bar")
                }
                Note { text: qsTr("A small amber flag where Audiobookshelf holds a different position for this book, for example after listening on your phone. Click it to jump there.") }
            }
            FormRow {
                label: qsTr("Progress")
                Note { Layout.topMargin: 6; text: qsTr("Synced to your server every 15 seconds while playing, and on pause and seek.") }
            }
            FormRow {
                visible: root.cross !== null
                label: qsTr("Continue")
                CheckBox {
                    objectName: "continueSwitch"
                    text: qsTr("Continue between listening and reading")
                    checked: root.cross ? root.cross.enabled : true
                    onToggled: root.cross.enabled = checked
                    Accessible.name: qsTr("Continue between listening and reading")
                }
                Note { text: qsTr("Listen starts where you stopped reading, and Read opens where you stopped listening, whichever you used last. Needs the ebook sync server below. Nothing moves while a book is playing.") }
            }

            // ------------------------------------------------------ remote access
            Section { title: qsTr("Remote access") }
            RemoteAccessForm { Layout.fillWidth: true; session: root.session; serverText: root.session ? root.session.serverUrl : "" }
            Section { title: qsTr("Devices"); visible: devices.visible }
            DevicesPanel { id: devices; Layout.fillWidth: true; session: root.session }

            // ------------------------------------------------------ ebook sync
            Section { title: qsTr("Ebook sync server (BookBridge)"); visible: root.reader !== null }
            FormRow {
                visible: root.reader !== null
                label: qsTr("Server address")
                TextField {
                    id: bbUrl
                    Layout.fillWidth: true
                    text: root.reader ? root.reader.serverUrl : ""
                    placeholderText: qsTr("https://host:5758/koreader")
                    selectByMouse: true
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoPredictiveText
                    Accessible.name: qsTr("Ebook sync server address")
                }
                PlainHttpWarning { address: bbUrl.text }
                Note { text: qsTr("Optional. Ebooks open in the reader without it. Set it for Read Along on Now Playing and to continue between listening and reading.") }
            }
            FormRow {
                visible: root.reader !== null
                label: qsTr("User name")
                TextField {
                    id: bbUser
                    Layout.fillWidth: true
                    text: root.reader ? root.reader.user : ""
                    selectByMouse: true
                    Accessible.name: qsTr("Ebook sync user name")
                }
            }
            FormRow {
                visible: root.reader !== null
                label: qsTr("Password")
                TextField {
                    id: bbPass
                    Layout.fillWidth: true
                    echoMode: TextInput.Password
                    placeholderText: root.reader && root.reader.configured ? qsTr("Unchanged") : ""
                    selectByMouse: true
                    Accessible.name: qsTr("Ebook sync password")
                }
                Note { text: qsTr("Kept in the system keychain, never in a settings file.") }
            }
            FormRow {
                visible: root.reader !== null
                label: ""
                RowLayout {
                    spacing: 8
                    Button {
                        text: qsTr("Save")
                        onClicked: { root.reader.saveServer(bbUrl.text, bbUser.text, bbPass.text); bbPass.text = "" }
                        Accessible.name: qsTr("Save ebook sync settings")
                    }
                    Button {
                        text: qsTr("Test Connection")
                        enabled: root.reader !== null && root.reader.configured
                        onClicked: root.reader.testConnection()
                        Accessible.name: qsTr("Test the ebook sync connection")
                    }
                    Button {
                        text: qsTr("Remove")
                        enabled: root.reader !== null && root.reader.configured
                        onClicked: { root.reader.clearServer(); bbUrl.text = ""; bbUser.text = ""; bbPass.text = "" }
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
            FormRow {
                visible: root.reader !== null
                label: qsTr("Highlight")
                CheckBox {
                    text: qsTr("Highlight the sentence being read")
                    checked: root.reader && root.reader.highlight
                    onToggled: root.reader.highlight = checked
                    Accessible.name: qsTr("Highlight the sentence being read")
                }
            }

            // ------------------------------------------------------ storage
            Section { title: qsTr("Storage") }
            FormRow {
                label: qsTr("Downloads")
                Label {
                    textFormat: Text.PlainText
                    Layout.topMargin: 6
                    text: root.downloads
                          ? qsTr("%1, %2").arg(Fmt.plural(root.downloads.count, qsTr("book"), qsTr("books"))).arg(root.sizeText(root.downloads.totalBytes))
                          : qsTr("Not available in this version")
                    color: root.downloads ? Theme.text : Theme.secondaryText
                }
            }
            FormRow {
                label: qsTr("Cache size")
                RowLayout {
                    spacing: 10
                    ComboBox {
                        enabled: root.downloads !== null
                        model: root.prefs.cacheChoices.map(function (m) { return m >= 1024 ? qsTr("%1 GB").arg(m / 1024) : qsTr("%1 MB").arg(m) })
                        currentIndex: Math.max(0, root.prefs.cacheChoices.indexOf(root.downloads && root.downloads.cacheLimitMB > 0 ? root.downloads.cacheLimitMB : root.prefs.cacheLimitMB))
                        onActivated: i => { root.prefs.cacheLimitMB = root.prefs.cacheChoices[i]; if (root.downloads) root.downloads.cacheLimitMB = root.prefs.cacheLimitMB }
                        Accessible.name: qsTr("Cache size limit")
                    }
                    Label {
                        textFormat: Text.PlainText
                        visible: root.downloads !== null
                        text: qsTr("%1 used").arg(root.downloads ? root.sizeText(root.downloads.cacheBytes) : "")
                        color: Theme.secondaryText
                    }
                }
                Note { text: qsTr("Cover images only. Downloaded books are not part of the cache.") }
                Button {
                    text: qsTr("Clear Cache")
                    enabled: root.downloads !== null && root.downloads.cacheBytes > 0
                    onClicked: root.downloads.clearCache()
                    Accessible.name: qsTr("Clear cache")
                }
            }

            // ---------------------------------------------------- appearance
            Section { title: qsTr("Appearance") }
            FormRow {
                label: qsTr("Theme")
                Note { Layout.topMargin: 6; text: qsTr("Follows the system light or dark setting and accent colour.") }
            }

            // ---------------------------------------------------- accessibility
            Section { title: qsTr("Accessibility") }
            FormRow {
                label: qsTr("Motion")
                CheckBox {
                    objectName: "reduceMotionSwitch"
                    text: qsTr("Reduce motion")
                    checked: root.prefs.reduceMotion
                    onToggled: root.prefs.reduceMotion = checked
                    Accessible.name: qsTr("Reduce motion")
                }
                Note { text: qsTr("Turns off the animations in the app, such as the reader's page-turn slide and fade.") }
            }

            // ---------------------------------------------------- shortcuts
            Section { title: qsTr("Keyboard Shortcuts") }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                columnSpacing: 16
                rowSpacing: 5
                Accessible.role: Accessible.Table
                Accessible.name: qsTr("Keyboard shortcuts")
                Repeater {
                    model: [
                        { keys: qsTr("Space"), what: qsTr("Play or pause") },
                        { keys: qsTr("J  /  K"), what: qsTr("Skip back / forward") },
                        { keys: qsTr("Left  /  Right"), what: qsTr("Skip back / forward on the Now Playing page") },
                        { keys: qsTr("[  /  ]"), what: qsTr("Slower / faster") },
                        { keys: "Ctrl+Left  /  Ctrl+Right", what: qsTr("Skip back / forward") },
                        { keys: qsTr("M"), what: qsTr("Mute or unmute") },
                        { keys: "Ctrl+Up  /  Ctrl+Down", what: qsTr("Volume up / down") },
                        { keys: qsTr("P  /  N  (or Ctrl+[  /  Ctrl+])"), what: qsTr("Previous / next chapter") },
                        { keys: "Ctrl+B", what: qsTr("Add a bookmark at this spot") },
                        { keys: "Ctrl+T", what: qsTr("Start or cancel the sleep timer") },
                        { keys: "Ctrl+N", what: qsTr("Show or hide Now Playing") },
                        { keys: "Ctrl+F", what: qsTr("Search") },
                        { keys: "Ctrl+R  /  F5", what: qsTr("Sync now: refresh the library and progress") },
                        { keys: "Ctrl+1 … Ctrl+5", what: qsTr("Library, Continue Listening, Authors, Series, Downloads") },
                        { keys: "Ctrl+,", what: qsTr("Settings") },
                        { keys: "Ctrl+G  /  Ctrl+Shift+L", what: qsTr("Grid / list") },
                        { keys: "Ctrl+Q", what: qsTr("Quit") }
                    ]
                    delegate: RowLayout {
                        id: sc
                        required property var modelData
                        Layout.columnSpan: 2
                        Layout.fillWidth: true
                        spacing: 16
                        Accessible.role: Accessible.Row
                        Accessible.name: qsTr("%1: %2").arg(modelData.what).arg(modelData.keys)
                        Label {
                            textFormat: Text.PlainText
                            Layout.preferredWidth: root.narrow ? 120 : 170
                            Layout.alignment: Qt.AlignTop
                            horizontalAlignment: Text.AlignRight
                            wrapMode: Text.Wrap
                            text: sc.modelData.keys
                            Accessible.ignored: true
                        }
                        Label {
                            textFormat: Text.PlainText
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            text: sc.modelData.what
                            color: Theme.secondaryText
                            wrapMode: Text.Wrap
                            Accessible.ignored: true
                        }
                    }
                }
            }
            Note { Layout.topMargin: 6; text: qsTr("On macOS, Ctrl means the Command key.") }

            // --------------------------------------------------------- updates
            Section { title: qsTr("Updates"); visible: root.upd.supported }
            FormRow {
                visible: root.upd.supported
                label: qsTr("Check")
                CheckBox {
                    objectName: "checkUpdatesSwitch"
                    text: qsTr("Check for updates on start")
                    checked: root.prefs.checkUpdates
                    onToggled: root.prefs.checkUpdates = checked
                    Accessible.name: qsTr("Check for updates on start")
                    Accessible.description: qsTr("Asks github.com once at start whether a newer release exists")
                }
                Note { text: qsTr("Contacts github.com (api.github.com, and its download hosts when you press Update). It is the only built-in network address in Oriel, it is used for nothing else, and nothing is sent but the request itself.") }
            }
            FormRow {
                visible: root.upd.supported
                label: qsTr("Channel")
                CheckBox {
                    objectName: "includePrereleasesSwitch"
                    text: qsTr("Include release candidates")
                    checked: root.upd.includePrereleases
                    onToggled: root.upd.includePrereleases = checked
                    Accessible.name: qsTr("Include release candidates")
                    Accessible.description: qsTr("Also offers test builds (release candidates). They may be less stable. Off by default.")
                }
                Note { text: qsTr("Also offers test builds (release candidates). They may be less stable. Off by default.") }
            }
            FormRow {
                visible: root.upd.supported
                label: qsTr("Version")
                RowLayout {
                    spacing: 8
                    Button {
                        objectName: "checkNowButton"
                        text: qsTr("Check now")
                        enabled: !root.upd.busy
                        onClicked: root.upd.checkNow()
                        Accessible.name: qsTr("Check now")
                        Accessible.description: qsTr("Looks for a newer version of Oriel on GitHub")
                    }
                    Button { // plain-ok: app-owned action label
                        objectName: "updateButton"
                        visible: root.upd.installVisible && root.upd.canUpdate
                        text: root.upd.actionText
                        enabled: !root.upd.busy
                        highlighted: true
                        onClicked: root.upd.update()
                        Accessible.name: root.upd.actionText
                        Accessible.description: root.upd.actionText === qsTr("Update") ? qsTr("Downloads the new version, checks it, and starts the install") : qsTr("Opens the release page in your browser")
                    }
                    Button {
                        objectName: "updateCancelButton"
                        visible: root.upd.state === "downloading"
                        text: qsTr("Cancel")
                        onClicked: root.upd.cancel()
                        Accessible.name: qsTr("Cancel the download")
                    }
                    Button {
                        objectName: "updateRestartButton"
                        visible: root.upd.restartPending
                        text: qsTr("Restart now")
                        onClicked: root.upd.restart()
                        Accessible.name: qsTr("Restart Oriel to use the new version")
                    }
                }
                Label {
                    objectName: "updateStatus"
                    visible: text.length > 0
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: root.upd.message
                    color: root.upd.state === "error" || root.upd.state === "failed" ? Theme.error : Theme.text
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                ProgressBar {
                    objectName: "updateProgress"
                    visible: root.upd.state === "downloading"
                    Layout.fillWidth: true
                    from: 0; to: 1
                    value: root.upd.progress
                    Accessible.name: qsTr("Download progress")
                }
                Note {
                    objectName: "updateNotes"
                    visible: root.upd.canUpdate && root.upd.notes.length > 0
                    textFormat: Text.PlainText
                    text: root.upd.notes
                }
            }

            // --------------------------------------------------------- about
            Section { title: qsTr("About Oriel") }
            FormRow {
                label: qsTr("Version")
                ColumnLayout {
                    spacing: 2
                    Label { textFormat: Text.PlainText; Layout.topMargin: 6; text: root.info ? root.info.displayName : qsTr("Oriel (development build)") }
                    Label {
                        textFormat: Text.PlainText
                        id: buildLine
                        visible: root.info !== null
                        text: root.info ? (root.info.buildId.length ? qsTr("Build %1 (click to copy)").arg(root.info.buildId) : qsTr("Release build (click to copy)")) : ""
                        color: Theme.secondaryText; font.pointSize: Theme.smallPt
                        Accessible.role: Accessible.Button; Accessible.name: qsTr("Copy the version and build id")
                        Accessible.onPressAction: buildLine.copyVersion()
                        function copyVersion() { versionClip.text = root.info.copyText; versionClip.selectAll(); versionClip.copy() }
                        TextEdit { id: versionClip; visible: false }
                        TapHandler { onTapped: buildLine.copyVersion() }
                    }
                }
            }
            FormRow {
                label: qsTr("Licence")
                Label { textFormat: Text.PlainText; Layout.fillWidth: true; Layout.topMargin: 6; wrapMode: Text.Wrap; text: qsTr("Free software under the MIT License. No telemetry. Network traffic goes to your own server, plus github.com for the update check, which you can switch off.") }
                Button {
                    text: qsTr("Show Licence…")
                    onClicked: licence.open()
                    Accessible.name: qsTr("Show licence text")
                }
                Button {
                    text: qsTr("Licences…")
                    onClicked: { root.loadNotices(); notices.open() }
                    Accessible.name: qsTr("Show third-party licences")
                }
            }
            FormRow {
                label: qsTr("Server software")
                Note { Layout.topMargin: 6; text: qsTr("Oriel is an unofficial community desktop client for Audiobookshelf. Not affiliated with the Audiobookshelf project.") }
            }
            Item { Layout.preferredHeight: 28 }

            Dialog {
                id: notices
                parent: Overlay.overlay
                anchors.centerIn: parent
                modal: true
                width: Math.min(640, root.width - 40)
                height: Math.min(520, root.height - 40)
                title: qsTr("Third-party licences")
                standardButtons: Dialog.Close
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    Label { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.MarkdownText; text: root.noticesText; font.pointSize: Theme.smallPt }
                }
            }

            Dialog {
                id: licence
                parent: Overlay.overlay
                anchors.centerIn: parent
                modal: true
                width: Math.min(520, root.width - 40)
                height: Math.min(420, root.height - 40)
                title: qsTr("MIT License")
                standardButtons: Dialog.Close
                ScrollView {
                    anchors.fill: parent
                    contentWidth: availableWidth
                    Label { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; text: root.mitText; font.pointSize: Theme.smallPt }
                }
            }
        }
    }
}
