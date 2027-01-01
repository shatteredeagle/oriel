// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../components"

// The phone sign-in as three short steps, one thing per screen (replaces the old single form):
//   1 Server  ->  2 Connect and approve (direct server: a "Connected" moment; Oriel gateway: pairing code)  ->  3 Sign in.
// Step 1 asks the session what is at the address (session.probeServer, answers in session.probeJson); step 2 shows the pairing
// (session.gatewayJson, the gateway* calls); step 3 is the sign-in (session.login). Back is on steps 2 and 3. Every state change is
// also read aloud (platform.announce) because TalkBack does not follow a live region in Qt.
Rectangle {
    id: root
    property QtObject session
    property QtObject platform: null            // PlatformServices (announce, shareText); null in tests and on the desktop
    color: Theme.window

    property alias serverText: urlField.text
    property alias userText: userField.text
    property alias passText: passField.text
    property string localError: ""
    readonly property string shownError: localError.length ? localError : (step === 3 && session ? session.error : "")
    readonly property bool plainHttp: httpWarn.plainHttp
    property int step: 1                         // 1 server, 2 connect and approve, 3 sign in
    // The restore splash gave up (escape or ceiling) while the saved sign-in is still being read: the session is busy, but the form
    // must work, or the escape leads nowhere. Once the user presses Sign in the busy state is theirs again (R3U-9).
    property bool restoreGaveUp: false
    property string note: ""             // why this page is showing (the restore gave up); shown above the title, inside the scrolling form
    property bool submitted: false
    property var reader: null                    // the ebook reader: gets the sign-in to try against the ebook sync address the gateway filled in
    readonly property bool busy: session ? (session.busy && (!restoreGaveUp || submitted)) : false
    Connections { target: root.session; ignoreUnknownSignals: true; function onBusyChanged() { if (!root.session.busy) root.submitted = false } }

    function parse(j) { try { return JSON.parse(j || "{}") } catch (e) { return {} } }
    readonly property var probe: parse(session ? session.probeJson : "")
    readonly property var gw: parse(session ? session.gatewayJson : "")
    readonly property string probeState: probe.state || "idle"
    readonly property bool gateway: probeState === "gateway"
    readonly property string gwPhase: gw.phase || "none"
    property bool awaitingProbe: false           // the user pressed Continue and the answer has not come yet
    property bool copied: false
    property bool claimOpen: false
    property bool advanced: false                // step 1: the Cloudflare Access token fields are open
    function mmss(s) { var m = Math.floor(s / 60), r = s % 60; return m + ":" + (r < 10 ? "0" : "") + r }
    function spaced(code) { return (code || "").split("").join(" ") }
    function announce(text) { if (platform && platform.announce && text && text.length) platform.announce(text) }

    // ---- what each screen says (also what is announced)
    readonly property string gwStatus: {
        switch (gwPhase) {
        case "starting": return qsTr("Contacting the gateway…")
        case "waiting": return qsTr("Waiting for approval. Oriel checks by itself and moves on as soon as the owner approves.")
        case "connecting": return qsTr("Approved. Connecting through the gateway…")
        case "approved": return qsTr("Approved. This device is connected through the gateway.")
        case "denied": return qsTr("The owner denied this request.")
        case "expired": return qsTr("The code expired before it was approved.")
        case "revoked": return qsTr("The gateway says this device has no access. Request access again.")
        case "offline": return qsTr("The gateway cannot be reached right now. Oriel tries again by itself.")
        case "storeWait": return qsTr("Waiting for the password store. Your pairing is kept; Oriel tries again by itself.")
        case "error": return gw.message && gw.message.length ? gw.message : qsTr("The request could not be sent. Try again.")
        default: return ""
        }
    }
    readonly property bool gwBad: ["denied", "expired", "revoked", "offline", "storeWait", "error"].indexOf(gwPhase) >= 0
    // After the owner approves, the page moves on to step 3 by itself; the Approved text stays up for this pause (TalkBack reads it).
    // The timer only runs on the approved screen, so Back, Cancel or any other step change cancels it.
    Timer {
        id: autoAdvance
        interval: 1500
        running: root.step === 2 && root.gateway && root.gwPhase === "approved"
        onTriggered: { root.step = 3; root.announce(qsTr("Step 3 of 3. Sign in")) }
    }
    onGwStatusChanged: if (step === 2 && gateway && gwStatus.length) announce(gwStatus)
    onProbeStateChanged: {
        if (probeState === "refused") advanced = true
        if (!awaitingProbe) return
        if (probeState === "direct" || probeState === "gateway") {
            awaitingProbe = false
            if (probe.address) urlField.text = probe.address      // the address as Oriel will use it (https:// added, no trailing slash)
            step = 2
            announce(probeState === "direct" ? qsTr("Step 2 of 3. Connected to %1").arg(probe.host) : qsTr("Step 2 of 3. Get this device approved"))
        } else if (probeState !== "checking" && probeState !== "idle") {
            awaitingProbe = false
            announce(probe.message)
            urlField.forceActiveFocus()
        }
    }
    // The gateway or Cloudflare Access refused the app: the fix (the token fields) is shown, as the old form did
    readonly property bool refused: session ? session.remoteAccessBlocked === true : false
    onRefusedChanged: if (refused) advanced = true
    onStepChanged: { releaseInput(); focusLater.restart() }

    // ---- keyboard (ported from the old page): how much of this page the on-screen keyboard covers, in screen coordinates on both
    // sides. Test hook: tests set keyboardRectOverride ({y, height}) and imVisibleOverride. An input method that reports itself visible with
    // a stale or empty rectangle (seen after Sign Out) must not squeeze the form: the overlap is ignored when the rectangle is empty and
    // never takes more than 55% of the page.
    property var keyboardRectOverride: null
    property var imVisibleOverride: null
    readonly property real keyboardOverlap: {
        var vis = imVisibleOverride !== null ? imVisibleOverride : Qt.inputMethod.visible
        if (!vis) return 0
        var rect = keyboardRectOverride ? keyboardRectOverride : Qt.inputMethod.keyboardRectangle
        if (!(rect.height > 0)) return 0
        var bottom = root.mapToGlobal(0, root.height).y
        return Math.min(root.height * 0.55, Math.max(0, bottom - rect.y))
    }

    // Continue on step 1: save a typed Cloudflare token first, then ask the session what is at the address.
    function checkServer() {
        localError = ""
        if (!urlField.text.trim().length) { localError = qsTr("Enter the address of your server."); urlField.forceActiveFocus(); return }
        if (!access.commitIfFilled()) { advanced = true; return }
        releaseInput()
        awaitingProbe = true
        announce(qsTr("Checking the address"))
        session.probeServer(urlField.text.trim())
    }
    // Sign in on step 3 (same checks and same four error texts as the old form).
    function submit() {
        var url = urlField.text.trim()
        localError = ""
        if (!url.length) { localError = qsTr("Enter the address of your server."); step = 1; urlField.forceActiveFocus(); return }
        if (!userField.text.trim().length) { localError = qsTr("Enter your username."); userField.forceActiveFocus(); return }
        if (!passField.text.length) { localError = qsTr("Enter your password."); passField.forceActiveFocus(); return }
        releaseInput()
        submitted = true
        if (reader) reader.offerCredentials(userField.text.trim(), passField.text)   // tried once against the profile's BookBridge address; kept only if it works
        session.login(root.probe.address || url, userField.text.trim(), passField.text)
        if (session.serverUrl.length) urlField.text = session.serverUrl      // Session normalises the address; show what it kept
    }
    // Back: one step, or true when there was nothing to go back to (the window's Back key uses this).
    function back() {
        if (step === 3) { step = 2; return true }
        if (step === 2) { changeServer(); return true }
        return false
    }
    function changeServer() {
        if (gateway && (gwPhase === "waiting" || gwPhase === "starting")) session.gatewayCancel()
        awaitingProbe = false; copied = false; claimOpen = false; localError = ""
        session.probeReset()
        step = 1
    }
    // Drops the focus from the text fields and hides the keyboard. A field that keeps (or is given) the focus while the page
    // is not on screen made Android show the keyboard over Home right after signing in.
    function releaseInput() {
        if (urlField.activeFocus || userField.activeFocus || passField.activeFocus) root.forceActiveFocus()
        Qt.inputMethod.hide()
    }
    function fill() {
        passField.text = ""; localError = ""; step = 1; copied = false; claimOpen = false; awaitingProbe = false
        if (!session) return
        session.probeReset()
        urlField.text = session.serverUrl
        userField.text = session.username
        focusLater.restart()
    }
    // The first field of the step takes the focus (and the keyboard) once the page has been up for a moment, the core's answer about the
    // saved session is in (session.ready; mocks and the desktop have no such property) and it is still showing. At launch this page is up
    // for a while before a saved session is restored; a keyboard raised for it stayed on screen over Home afterwards.
    Timer {
        id: focusLater
        interval: 900
        repeat: true
        onTriggered: {
            if (!root.visible || !root.session) { stop(); return }
            if (root.session.ready === false) return            // keep waiting for the core
            stop()
            // the session may have filled in its address and user name since fill() ran (it restores from the settings)
            if (!urlField.text.length) urlField.text = root.session.serverUrl
            if (!userField.text.length) userField.text = root.session.username
            if (root.step === 1) urlField.forceActiveFocus()
            else if (root.step === 3) (userField.text.length ? passField : userField).forceActiveFocus()
        }
    }
    onVisibleChanged: if (visible) fill(); else { focusLater.stop(); passField.text = ""; showPw.checked = false; releaseInput() }
    // The saved address and user name can arrive after the page is up. Fill a field that is still empty whenever they do; what the user
    // typed is never replaced.
    Connections {
        target: root.session
        ignoreUnknownSignals: true
        function onServerUrlChanged() { if (root.visible && !urlField.text.length && root.session.serverUrl) urlField.text = root.session.serverUrl }
        function onUsernameChanged() { if (root.visible && !userField.text.length && root.session.username) userField.text = root.session.username }
        function onChanged() { onServerUrlChanged(); onUsernameChanged() }   // C++ Session and RemoteSession notify with changed()
    }
    // a failed sign-in is read aloud
    onShownErrorChanged: if (shownError.length) announce(shownError)

    // ------------------------------------------------------------------ pieces
    component Heading: Label {
        textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap
        font.pointSize: Theme.titlePt; font.weight: Font.DemiBold; color: Theme.text
        Accessible.role: Accessible.Heading
    }
    component Body: Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.secondaryText }
    component FieldLabel: Label { Layout.topMargin: 4; color: Theme.text; font.weight: Font.DemiBold; font.pointSize: Theme.smallPt; Accessible.ignored: true }
    // text plus a bordered box, never colour alone
    component Notice: Rectangle {
        id: notice
        property string message
        property bool bad: false
        Layout.fillWidth: true
        visible: message.length > 0
        implicitHeight: noticeText.implicitHeight + 16
        radius: 8
        color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.10)
        border.width: 1
        border.color: Qt.alpha(bad ? Theme.error : Theme.highlight, 0.55)
        Accessible.role: Accessible.AlertMessage
        Accessible.name: message
        Label { id: noticeText; textFormat: Text.PlainText; anchors.fill: parent; anchors.margins: 8; text: notice.message; wrapMode: Text.Wrap
                color: notice.bad ? Theme.error : Theme.text; Accessible.ignored: true }
    }
    component Action: PrimaryButton {
        Layout.fillWidth: true; Layout.minimumHeight: 56; Layout.topMargin: 8
        font.weight: Font.DemiBold
    }
    component Quiet: Button {
        Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
    }
    // a small text link: still a 48 dp touch target
    component LinkButton: AbstractButton {
        id: link
        Layout.minimumHeight: Theme.touchMin
        Layout.fillWidth: true
        contentItem: Label { textFormat: Text.PlainText; text: link.text; color: Theme.highlight; font.underline: true; font.pointSize: Theme.smallPt
                             verticalAlignment: Text.AlignVCenter; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; Accessible.ignored: true }
        background: Rectangle { color: link.down ? Theme.hover : "transparent"; radius: 6; border.width: link.visualFocus ? 2 : 0; border.color: Theme.highlight }
    }
    TextEdit { id: clip; visible: false }        // only to put text on the clipboard

    // ------------------------------------------------------------------ header: Back, "1 of 3", progress
    Item {
        id: header
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: Theme.safeTop }
        height: 4 + Theme.touchMin + 2 + 4 + 12
        readonly property real w: Math.min(460, root.width - 2 * Theme.gutter - Theme.safeLeft - Theme.safeRight)
        Button {
            id: backBtn
            objectName: "onboardingBack"
            x: (root.width - header.w) / 2 - 8; y: 4
            visible: root.step > 1        // on step 1 there is nothing to go back to (first launch)
            implicitWidth: Math.max(Theme.touchMin, implicitContentWidth + 24)
            implicitHeight: Theme.touchMin
            flat: true
            text: qsTr("Back")
            Accessible.name: root.step === 3 ? qsTr("Back to step 2, connect") : qsTr("Back to step 1, change the server")
            onClicked: root.back()
        }
        Label {
            textFormat: Text.PlainText
            x: (root.width + header.w) / 2 - width; y: 4; height: Theme.touchMin
            verticalAlignment: Text.AlignVCenter
            color: Theme.secondaryText
            text: qsTr("%1 of 3").arg(root.step)
            Accessible.name: qsTr("Step %1 of 3").arg(root.step)
        }
        Row {
            x: (root.width - header.w) / 2; y: 4 + Theme.touchMin + 2
            width: header.w; spacing: 6
            Repeater {
                model: 3
                Rectangle { width: (header.w - 12) / 3; height: 4; radius: 2; color: index < root.step ? Theme.highlight : Theme.separator; Accessible.ignored: true }
            }
        }
    }

    Flickable {
        id: flick
        anchors { left: parent.left; right: parent.right; top: header.bottom; bottom: parent.bottom; bottomMargin: root.keyboardOverlap }
        contentWidth: width
        contentHeight: Math.max(height, col.implicitHeight + 32 + Theme.safeBottom)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        interactive: contentHeight > height
        function ensureVisible(item) {
            var p = item.mapToItem(contentItem, 0, 0)
            if (p.y < contentY + 8) contentY = Math.max(0, p.y - 24)
            else if (p.y + item.height > contentY + height - 8) contentY = Math.min(contentHeight - height, p.y + item.height - height + 24)
        }
        // the keyboard needs a moment to appear; then keep the focused field above it
        Timer { id: reveal; interval: 250; property Item target; onTriggered: if (target) flick.ensureVisible(target) }
        function reveal(item) { reveal.target = item; reveal.restart() }
        Connections { target: root; function onKeyboardOverlapChanged() { if (root.Window.activeFocusItem) reveal.restart() } }

        ColumnLayout {
            id: col
            width: header.w
            x: (flick.width - width) / 2
            y: 16
            spacing: 12

            Label {
                objectName: "restoreGaveUpNote"
                visible: root.note.length > 0
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: root.note
                wrapMode: Text.Wrap
                color: Theme.secondaryText
            }

            // ========================================================== step 1: server
            ColumnLayout {
                visible: root.step === 1
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Where is your server?") }
                Body { text: qsTr("Enter the address you use in a browser. Oriel checks it before you sign in.") }
                FieldLabel { text: qsTr("Server address") }
                TextField {
                    id: urlField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    placeholderText: "https://books.example.com"
                    inputMethodHints: Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                    EnterKey.type: Qt.EnterKeyGo
                    enabled: root.probeState !== "checking"
                    Accessible.name: qsTr("Server address")
                    Accessible.description: qsTr("For example books.example.com. https is added if you leave it out.")
                    onAccepted: root.checkServer()
                    onActiveFocusChanged: if (activeFocus) flick.reveal(urlField)
                }
                Body { font.pointSize: Theme.smallPt; text: qsTr("For example books.example.com. If you leave out https://, Oriel adds it. If your server lives under a path, include it, for example example.com/audiobookshelf.") }
                PlainHttpWarning { id: httpWarn; address: urlField.text; touch: true }
                Notice { bad: true; message: root.localError.length && root.step === 1 ? root.localError : (root.probeState !== "checking" && root.probeState !== "idle" && root.probeState !== "direct" && root.probeState !== "gateway" ? root.probe.message || "" : "") }
                Body {
                    visible: root.probeState === "unreachable" && root.localError.length === 0
                    font.pointSize: Theme.smallPt
                    text: qsTr("Check the spelling, that your phone is online, and that the server is running.")
                }
                Notice { message: root.probeState === "checking" ? qsTr("Checking the address…") : "" }
                Action {
                    id: continueBtn
                    text: root.probeState === "checking" ? qsTr("Checking…") : qsTr("Continue")
                    enabled: root.probeState !== "checking"
                    Accessible.name: root.probeState === "checking" ? qsTr("Checking the address") : qsTr("Continue: check this address")
                    onClicked: root.checkServer()
                }
                LinkButton {
                    id: advLink
                    text: qsTr("Advanced: Cloudflare Access token")
                    Accessible.name: qsTr("Advanced: Cloudflare Access token")
                    Accessible.description: root.advanced ? qsTr("Expanded") : qsTr("Collapsed. Only for servers behind Cloudflare Access with a service token")
                    onClicked: root.advanced = !root.advanced
                }
                RemoteAccessForm {
                    id: access
                    Layout.fillWidth: true
                    visible: root.advanced
                    session: root.session
                    touch: true
                    tokenOnly: true
                    serverText: root.serverText
                }
            }

            // ========================================================== step 2, direct server: the "Connected" moment
            ColumnLayout {
                visible: root.step === 2 && !root.gateway
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Connected") }
                Notice { message: qsTr("Connected to %1").arg(root.probe.host || "") }
                Body { text: qsTr("This is an Audiobookshelf server. Next you sign in with your account.") }
                Action { text: qsTr("Continue"); Accessible.name: qsTr("Continue to sign in"); onClicked: root.step = 3 }
                Quiet { text: qsTr("Change server"); Accessible.name: qsTr("Change server: go back and enter another address"); onClicked: root.changeServer() }
            }

            // ========================================================== step 2, gateway: pairing
            ColumnLayout {
                id: gwCol
                visible: root.step === 2 && root.gateway
                Layout.fillWidth: true; spacing: 12
                readonly property string ph: root.gwPhase
                readonly property bool live: ph === "waiting" || ph === "starting"
                readonly property bool ended: ph === "denied" || ph === "expired" || ph === "revoked" || ph === "none" || ph === "error"
                Heading {
                    text: gwCol.ph === "approved" ? qsTr("Approved")
                        : gwCol.ph === "denied" ? qsTr("Request denied")
                        : gwCol.ph === "expired" ? qsTr("The code ran out")
                        : qsTr("Get this device approved")
                }
                Body {
                    visible: gwCol.live || gwCol.ph === "offline" || gwCol.ph === "none"
                    text: qsTr("This server sits behind an Oriel gateway. Its owner has to approve each new device once. Nothing is sent to the server until then.")
                }
                Notice { message: root.gwStatus; bad: root.gwBad }
                // waiting: what to tell the owner, the code, the fingerprint
                ColumnLayout {
                    visible: gwCol.ph === "waiting" && !!root.gw.userCode
                    Layout.fillWidth: true; spacing: 8
                    Label { textFormat: Text.PlainText; Layout.fillWidth: true; wrapMode: Text.Wrap; color: Theme.text; font.weight: Font.DemiBold
                            text: qsTr("What to do"); Accessible.role: Accessible.Heading }
                    Body { text: qsTr("1. Send the owner this code.") }
                    Body { text: qsTr("2. The owner checks that the key fingerprint below matches, then approves the device on the gateway admin page, or in Settings, Devices on a device that is already approved.") }
                    Rectangle {
                        Layout.fillWidth: true; implicitHeight: codeCol.implicitHeight + 24; radius: 8
                        color: Theme.surface; border.width: 1; border.color: Theme.separator
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Pairing code") + ": " + root.spaced((root.gw.userCode || "").replace("-", " dash ")) + ". " + qsTr("Key fingerprint") + ": " + (root.gw.fingerprint || "").replace(/-/g, " ")
                        ColumnLayout {
                            id: codeCol
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 12 }
                            spacing: 4
                            Label { textFormat: Text.PlainText; text: qsTr("Pairing code"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; text: root.gw.userCode || ""; font.pointSize: Theme.basePt * 2; font.weight: Font.Bold; font.family: "monospace"
                                    color: Theme.text; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.topMargin: 4; text: qsTr("Key fingerprint of this device"); color: Theme.secondaryText; font.pointSize: Theme.smallPt; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.fillWidth: true; text: root.gw.fingerprint || ""; font.family: "monospace"; wrapMode: Text.WrapAnywhere
                                    color: Theme.text; Accessible.ignored: true }
                            Label { textFormat: Text.PlainText; Layout.topMargin: 4; text: qsTr("Expires in %1").arg(root.mmss(root.gw.secondsLeft || 0)); color: Theme.secondaryText; Accessible.ignored: true }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true; spacing: 8
                        Button {
                            objectName: "copyCode"
                            Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin; text: qsTr("Copy code")
                            Accessible.name: qsTr("Copy the pairing code")
                            onClicked: { clip.text = root.gw.userCode || ""; clip.selectAll(); clip.copy(); root.copied = true; root.announce(qsTr("Code copied.")) }
                        }
                        Button {
                            objectName: "shareCode"
                            visible: !!root.platform && root.platform.canShareText === true
                            Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin; text: qsTr("Share code")
                            Accessible.name: qsTr("Share the pairing code with the owner")
                            onClicked: root.platform.shareText(qsTr("Oriel pairing code for %1: %2. Key fingerprint: %3").arg(root.probe.host || "").arg(root.gw.userCode || "").arg(root.gw.fingerprint || ""), qsTr("Share pairing code"))
                        }
                    }
                    Notice { message: root.copied ? qsTr("Code copied.") : "" }
                    LinkButton {
                        objectName: "claimLink"
                        text: qsTr("First device? Use the owner's claim code")
                        Accessible.name: qsTr("First device: enter the owner's one-time claim code")
                        Accessible.description: root.claimOpen ? qsTr("Expanded") : qsTr("Collapsed")
                        onClicked: root.claimOpen = !root.claimOpen
                    }
                    ColumnLayout {
                        visible: root.claimOpen
                        Layout.fillWidth: true; spacing: 8
                        TextField {
                            id: claimField
                            Layout.fillWidth: true; Layout.minimumHeight: 56
                            placeholderText: qsTr("Claim code, for example ABCDE-FGHJK")
                            inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                            enabled: !root.gw.claiming
                            Accessible.name: qsTr("One-time claim code")
                            onAccepted: root.session.gatewayClaim(text)
                            onActiveFocusChanged: if (activeFocus) flick.reveal(claimField)
                        }
                        Notice { bad: true; message: root.gw.message || "" }
                        Button {
                            Layout.fillWidth: true; Layout.minimumHeight: Theme.touchMin
                            enabled: claimField.text.trim().length > 0 && !root.gw.claiming
                            text: root.gw.claiming ? qsTr("Claiming…") : qsTr("Claim with code")
                            Accessible.name: qsTr("Claim this device with the one-time code")
                            onClicked: root.session.gatewayClaim(claimField.text)
                        }
                    }
                }
                Body { visible: gwCol.ph === "denied"; text: qsTr("Ask the owner why, and check that this is the right server. You can send a new request.") }
                Body { visible: gwCol.ph === "expired"; text: qsTr("A code lasts 10 minutes. Get a new one and send it to the owner again.") }
                Action {
                    visible: gwCol.ph === "approved"
                    text: qsTr("Continue")
                    Accessible.name: qsTr("Continue to sign in")
                    onClicked: root.step = 3
                }
                Action {
                    visible: gwCol.ended
                    text: gwCol.ph === "expired" ? qsTr("Get a new code") : qsTr("Request access again")
                    Accessible.name: gwCol.ph === "expired" ? qsTr("Get a new pairing code") : qsTr("Request access again")
                    onClicked: root.session.gatewayRequestAccess(root.probe.origin || root.serverText)
                }
                Action {
                    visible: !!root.gw.canRetry
                    text: qsTr("Try again")
                    Accessible.name: qsTr("Try again: contact the gateway or the password store now")
                    onClicked: root.session.gatewayRetry()
                }
                Quiet {
                    visible: gwCol.ph !== "approved"
                    text: gwCol.live ? qsTr("Cancel and change server") : qsTr("Change server")
                    Accessible.name: gwCol.live ? qsTr("Cancel this request and enter another server address") : qsTr("Change server: go back and enter another address")
                    onClicked: root.changeServer()
                }
            }

            // ========================================================== step 3: sign in
            ColumnLayout {
                visible: root.step === 3
                Layout.fillWidth: true; spacing: 12
                Heading { text: qsTr("Sign in") }
                Notice { message: qsTr("Connected to %1").arg(root.probe.host || "") }
                Body { text: qsTr("Your password is only sent to %1.").arg(root.probe.host || "") }
                FieldLabel { text: qsTr("Username") }
                TextField {
                    id: userField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData | Qt.ImhPreferLowercase
                    EnterKey.type: Qt.EnterKeyNext
                    enabled: !root.busy
                    Accessible.name: qsTr("Username")
                    onAccepted: passField.forceActiveFocus()
                    onActiveFocusChanged: if (activeFocus) flick.reveal(userField)
                }
                FieldLabel { text: qsTr("Password") }
                TextField {
                    id: passField
                    Layout.fillWidth: true; Layout.minimumHeight: 56
                    echoMode: showPw.checked ? TextInput.Normal : TextInput.Password
                    inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText | Qt.ImhSensitiveData
                    EnterKey.type: Qt.EnterKeyGo
                    enabled: !root.busy
                    Accessible.name: qsTr("Password")
                    onAccepted: root.submit()
                    onActiveFocusChanged: if (activeFocus) flick.reveal(passField)
                }
                CheckBox {
                    id: showPw
                    Layout.minimumHeight: Theme.touchMin
                    text: qsTr("Show password")
                    Accessible.name: qsTr("Show password")
                }
                Notice { bad: true; message: root.step === 3 ? root.shownError : "" }
                Action {
                    id: signInBtn
                    text: root.busy ? qsTr("Signing in…") : qsTr("Sign in")
                    enabled: !root.busy
                    Accessible.name: root.busy ? qsTr("Signing in") : qsTr("Sign in")
                    onClicked: root.submit()
                }
                Body { font.pointSize: Theme.smallPt; text: qsTr("Oriel remembers the server address and your username. Your password is never stored; Oriel keeps a sign-in token in the system keychain instead.") }
            }
            Item { Layout.preferredHeight: 8 }
        }
    }
}
