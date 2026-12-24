// SPDX-License-Identifier: MIT
import QtQuick
import QtQuick.Controls

// The page of the ebook reader: the page image (or the mock reader's text), and everything that turns pointer input
// into reader calls: taps, double and triple clicks, a mouse drag that selects, a touch swipe that turns the page, the
// mouse wheel, long press. Used by the desktop ReaderView and by the phone's mobile/ReaderPage; the chrome around it
// (toolbars, popups, the selection bar) stays with them. It sets the reader's viewport to its own size.
//
// Desktop (touch: false): a click opens a link or a highlight, otherwise it turns the page after 220 ms, the time a
// double or triple click needs to select a word or sentence instead; left 30% goes back, the rest forward.
// Touch (touch: true): there is no double tap to wait for (long press selects, see ReaderPage), so a tap acts at once:
// left third back, right third forward, centre `centreTapped()` (the page shows or hides its chrome). The zones are
// measured against zoneX/zoneW, the whole reading area, because on a tablet the text column is narrower than the screen.
Item {
    id: root
    property QtObject reader
    property bool touch: false
    property real zoneX: 0                       // touch: where this item starts inside the reading area
    property real zoneW: width                   // touch: width of the reading area
    property bool tapAnywhereForward: false      // touch: only the left edge strip goes back, everything else forward
    // a screen reader reads this page: its text goes into the accessible name (touch only; the desktop name is unchanged)
    property bool speakPage: false
    // desktop layout modes (the controller's effectiveMode): "scroll" scrolls the chapter with the wheel and does not turn on a click,
    // "spread" shows two pages, so a click on the left page goes back and on the right page forward
    readonly property string mode: reader && reader.effectiveMode !== undefined ? reader.effectiveMode : "paged"
    // page-turn animation for the paged modes: "none" | "slide" | "fade" (set by the desktop view; the phone leaves it off)
    property string animation: "none"
    readonly property bool animating: turnAnim.running
    property int _lastSpine: -1
    property int _lastPage: -1

    readonly property bool ready: reader !== null && reader.isOpen
    // right-to-left book (page-progression-direction rtl): Left is forward, a left tap or a swipe to the right turns forward, and a spread
    // has its first page on the right. The controller (reader.rtl) knows; the phone and the desktop view both get it from here.
    readonly property bool rtl: reader !== null && reader.rtl === true
    property real dragX: 0                       // where the pointer is during a selection drag (page coordinates), for the auto-scroll
    property real dragY: 0
    clip: true
    readonly property bool selectionDragging: selectDrag.active
    readonly property bool gapShown: ready && reader.ebookOnly !== true && reader.following === true && reader.audioInGap === true
    readonly property alias image: pageImage
    property real pendingTapX: 0
    // touch: a long press started a selection, so a following drag grows it instead of turning the page
    property bool growing: false

    signal centreTapped()

    function syncViewport() {
        if (reader && width > 0 && height > 0)
            reader.setViewport(width, height, Screen.devicePixelRatio)
    }
    onWidthChanged: syncViewport()
    onHeightChanged: syncViewport()
    Component.onCompleted: syncViewport()

    // A swipe to the left turns forward in a left-to-right book and back in a right-to-left one (the page edge you lift is the other one).
    function swipedLeft() { if (rtl) reader.prevPage(); else reader.nextPage() }
    function swipedRight() { if (rtl) reader.nextPage(); else reader.prevPage() }

    // One click or tap on the page.
    function pageTapped(x, y, count) {
        if (!reader || !ready) return
        tapTimer.stop()
        if (touch) {
            growing = false
            if (reader.hasSelection) { reader.clearSelection(); return }
            if (reader.tapAt(x, y)) return
            zoneTap(x + zoneX)
            return
        }
        if (count >= 3) { reader.selectSentenceAt(x, y); return }
        if (count === 2) { reader.selectWordAt(x, y); return }
        if (reader.hasSelection) { reader.clearSelection(); return }
        if (reader.tapAt(x, y)) return
        if (mode === "scroll") return                   // a click on scrolling text does nothing
        pendingTapX = x
        tapTimer.restart()
    }
    // touch: a tap at x (in reading-area coordinates) that no link or highlight took
    function zoneTap(areaX) {
        if (!reader || !ready) return
        var f = zoneW > 0 ? areaX / zoneW : 0.5
        if (rtl) f = 1 - f
        if (tapAnywhereForward) { if (f < 0.15) reader.prevPage(); else reader.nextPage(); return }
        if (f < 1 / 3) reader.prevPage()
        else if (f > 2 / 3) reader.nextPage()
        else centreTapped()
    }

    Accessible.role: Accessible.StaticText
    Accessible.name: {
        var base = qsTr("Page %1 of %2").arg(reader ? reader.page + 1 : 0).arg(reader ? reader.pageCount : 0)
        if (!speakPage || !ready || reader.pageText === undefined) return base
        return reader.revision >= 0 && reader.pageText.length > 0 ? base + ". " + reader.pageText : base
    }

    Image {
        id: pageImage
        visible: root.ready && root.reader.nativePage
        anchors.fill: parent
        source: visible ? "image://reader/page/" + root.reader.revision : ""
        cache: false
        asynchronous: false
        transform: Translate { id: shift }
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft
        verticalAlignment: Image.AlignTop
    }
    // The page that was on show, kept while a page turn animates so it can leave as the new one arrives (the provider keeps it: prev/<n>).
    Image {
        id: oldImage
        visible: turnAnim.running && source != ""
        z: 1
        anchors.fill: parent
        cache: false
        asynchronous: false
        transform: Translate { id: oldShift }
        fillMode: Image.PreserveAspectFit
        horizontalAlignment: Image.AlignLeft
        verticalAlignment: Image.AlignTop
        Accessible.ignored: true
    }
    Text { textFormat: Text.PlainText;   // stand-in page for the mock reader
        visible: root.ready && !root.reader.nativePage
        anchors.fill: parent
        text: visible ? root.reader.pageText : ""
        color: root.reader ? root.reader.textColor : Theme.text
        wrapMode: Text.Wrap
        font.pointSize: root.reader ? root.reader.fontSize : 13
        font.family: root.reader && root.reader.fontFamily === "sans" ? "sans-serif" : "serif"
        elide: Text.ElideRight
        Accessible.ignored: true
    }

    // A page turn, for the paged modes (nothing for scrolling, nothing when the app's Reduce motion is on):
    //  slide: the old page slides away to the side it leaves on while the new one slides in from the other, both fading;
    //  fade:  the old page cross-fades into the new one.
    // A turn that arrives while one is still playing (a key held down) cancels it at once: the new page simply shows.
    function noteTurn() {
        if (!reader || !ready) return
        var s = reader.chapterSpine, p = reader.page
        var first = _lastSpine < 0
        var same = s === _lastSpine && p === _lastPage
        var dir = s > _lastSpine || (s === _lastSpine && p > _lastPage) ? 1 : -1
        if (rtl) dir = -dir
        _lastSpine = s; _lastPage = p
        if (turnAnim.running) { turnAnim.stop(); return }
        if (first || same || animation === "none" || mode === "scroll" || Theme.reduceMotion) return
        turnAnim.dx = animation === "slide" ? dir * Math.min(width * 0.25, 160) : 0
        turnAnim.restart()
        turnStart.restart()
    }
    // by the time this fires the new page has been drawn (the revision changes after the page does), so the provider holds the old one as prev
    Timer {
        id: turnStart
        interval: 0
        onTriggered: {
            if (root.reader && root.reader.nativePage) {
                oldImage.source = ""
                if (turnAnim.running) oldImage.source = "image://reader/prev/" + root.reader.revision
            }
        }
    }
    ParallelAnimation {
        id: turnAnim
        property real dx: 0
        NumberAnimation { target: shift; property: "x"; from: turnAnim.dx; to: 0; duration: Theme.ms(180); easing.type: Easing.OutCubic }
        NumberAnimation { target: pageImage; property: "opacity"; from: 0.0; to: 1.0; duration: Theme.ms(180) }
        NumberAnimation { target: oldShift; property: "x"; from: 0; to: -turnAnim.dx; duration: Theme.ms(180); easing.type: Easing.OutCubic }
        NumberAnimation { target: oldImage; property: "opacity"; from: 1.0; to: 0.0; duration: Theme.ms(180) }
        onStopped: { shift.x = 0; pageImage.opacity = 1; oldShift.x = 0; oldImage.opacity = 1; oldImage.source = "" }
    }

    TapHandler {
        id: tap
        enabled: root.ready
        acceptedButtons: Qt.LeftButton
        onTapped: point => root.pageTapped(point.position.x, point.position.y, root.touch ? 1 : tap.tapCount)
        onLongPressed: {
            if (!root.ready) return
            tapTimer.stop()
            root.reader.selectWordAt(tap.point.position.x, tap.point.position.y)
            if (root.touch) root.growing = root.reader.hasSelection
        }
    }
    // a mouse drag selects text; a touch swipe turns the page
    DragHandler {
        id: selectDrag
        enabled: root.ready
        target: null
        acceptedDevices: PointerDevice.Mouse | PointerDevice.Stylus
        acceptedButtons: Qt.LeftButton
        onActiveChanged: { if (active) { tapTimer.stop(); root.dragX = centroid.pressPosition.x; root.dragY = centroid.pressPosition.y; root.reader.beginSelection(centroid.pressPosition.x, centroid.pressPosition.y) } }
        onCentroidChanged: { if (active) { root.dragX = centroid.position.x; root.dragY = centroid.position.y; root.reader.extendSelection(centroid.position.x, centroid.position.y) } }
    }
    DragHandler {
        id: swipe
        enabled: root.ready
        target: null
        acceptedDevices: PointerDevice.TouchScreen
        xAxis.enabled: true
        yAxis.enabled: root.growing
        onCentroidChanged: { if (active && root.growing) root.reader.extendSelection(centroid.position.x, centroid.position.y) }
        onActiveChanged: {
            if (active) return
            if (root.growing) return                       // finishing a selection drag: the page stays
            if (swipe.translation.x < -50) root.swipedLeft()
            else if (swipe.translation.x > 50) root.swipedRight()
        }
    }
    Timer {
        id: tapTimer
        interval: 220
        onTriggered: {
            var frac = root.mode === "spread" ? 0.5 : 0.3
            var onBackSide = root.rtl ? root.pendingTapX > root.width * (1 - frac) : root.pendingTapX < root.width * frac
            if (onBackSide) root.reader.prevPage(); else root.reader.nextPage()
        }
    }
    // Dragging a selection past the top or bottom edge (or holding it near the edge) scrolls the chapter toward the pointer, and the
    // selection follows; only scroll mode has anything to scroll.
    Timer {
        id: autoScroll
        interval: 30
        repeat: true
        running: selectDrag.active && root.mode === "scroll" && (root.dragY < 12 || root.dragY > root.height - 12)
        onTriggered: root.reader.autoScrollSelection(root.dragX, root.dragY)
    }
    WheelHandler {
        id: wheel
        enabled: root.ready
        property real acc: 0
        onWheel: event => {
            if (root.mode === "scroll") {
                // a trackpad reports pixels, a wheel notches (120 = three lines)
                var dy = event.pixelDelta.y !== 0 ? -event.pixelDelta.y : -event.angleDelta.y / 120 * 54
                if (root.reader.scrollBy(dy)) { acc = 0; return }
                // already at the end of the chapter: a few more notches carry on into the next (or the previous) one
                acc += dy
                if (acc >= 160) { acc = 0; root.reader.nextPage() }
                else if (acc <= -160) { acc = 0; root.reader.prevPage() }
                return
            }
            acc += event.angleDelta.y
            if (acc <= -120) { acc = 0; root.reader.nextPage() }
            else if (acc >= 120) { acc = 0; root.reader.prevPage() }
        }
    }
    Connections {
        target: root.reader
        ignoreUnknownSignals: true
        function onSelectionChanged() { if (!root.reader.hasSelection) root.growing = false }
        function onPageChanged() { root.growing = false; root.noteTurn() }
    }
}
