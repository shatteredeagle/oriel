// SPDX-License-Identifier: MIT
import QtQuick

// User preferences of the UI (not the server account). Plain properties with
// defaults; when the application has an organisation name (the real app does,
// the test and render harnesses do not) they are also persisted through
// QtCore Settings under the group "ui". Nothing here is a secret.
QtObject {
    id: prefs
    property real defaultRate: 1.0
    property int skipBack: 15          // seconds
    property int skipForward: 30
    property int sleepMinutes: 30      // 0 = end of chapter
    property int cacheLimitMB: 200     // the cover cache starts at 200 MB (CoverCache::m_max)
    property int sortKey: 0            // 0 title 1 author 2 series 3 added 4 progress 5 duration
    property bool sortDescending: false
    // phone settings (mobile/SettingsPage.qml). Stored here so the playback service can read them from the same
    // settings group later; QML alone does not apply them yet.
    property string headsetButtons: "skip"    // "skip" | "chapter": what the next/previous buttons of headsets and cars do
    property bool pauseOnUnplug: true
    property bool wifiOnly: true
    property bool reduceMotion: false          // Settings > Accessibility: no animations in the app (AppWindow hands it to Theme)
    property bool tapToSeek: false             // Settings > Playback: a click on the progress bar jumps there (off: only dragging the handle seeks)
    property bool showServerMarker: true       // Settings > Playback: the flag on the progress bar where the server holds the book (Scrubber, docs/sync.md)
    property bool checkUpdates: true           // Settings > Updates: ask GitHub for a newer release once per launch (UpdateChecker, docs/updates.md)
    property string bookRates: "{}"    // JSON {bookId: rate}: the speed remembered per book
    // phone reader (mobile/ReaderPage.qml). Font size, family, theme and line spacing are the ReaderController's own
    // persisted settings (shared with the desktop reader); these are the ones only the phone page has.
    property bool readerKeepScreenOn: true      // screen stays on while Read Along follows the audio or Listen is speaking
    property string readerMargin: "normal"      // "narrow" | "normal" | "wide": page margin
    property bool readerTapForward: false       // only the left edge strip goes back; a tap anywhere else goes forward

    readonly property var rates: [0.75, 1.0, 1.25, 1.5, 1.75, 2.0]
    // the phone speed sheet also offers these
    readonly property var extraRates: [2.5, 3.0]
    readonly property var skipChoices: [10, 15, 30, 45, 60]
    readonly property var sleepChoices: [15, 30, 45, 60, 0]
    readonly property var cacheChoices: [200, 512, 1024, 2048, 5120, 10240]

    property var _store: null
    readonly property var _keys: ["defaultRate", "skipBack", "skipForward", "sleepMinutes", "cacheLimitMB", "sortKey", "sortDescending", "headsetButtons", "pauseOnUnplug", "wifiOnly", "reduceMotion", "tapToSeek", "showServerMarker", "checkUpdates", "bookRates", "readerKeepScreenOn", "readerMargin", "readerTapForward"]

    function nearestRate(r) {
        var best = 0
        for (var i = 1; i < rates.length; ++i)
            if (Math.abs(rates[i] - r) < Math.abs(rates[best] - r)) best = i
        return best
    }
    // one step through the speed list; clamps at both ends
    function steppedRate(current, dir) {
        return rates[Math.max(0, Math.min(rates.length - 1, nearestRate(current) + dir))]
    }

    // Speed remembered per book (phone Now Playing); a book never changed plays at defaultRate.
    function rateFor(bookId) {
        try { var r = JSON.parse(bookRates)[String(bookId)]; return r > 0 ? r : defaultRate } catch (e) { return defaultRate }
    }
    function setRateFor(bookId, r) {
        if (!bookId) return
        var m = {}
        try { m = JSON.parse(bookRates) } catch (e) { m = {} }
        m[String(bookId)] = r
        bookRates = JSON.stringify(m)
    }

    Component.onCompleted: {
        if (!Qt.application.organization.length) return
        try {
            _store = Qt.createQmlObject('import QtCore; Settings { category: "ui" }', prefs, "PrefsStore")
        } catch (e) { return }
        for (var i = 0; i < _keys.length; ++i) {
            var v = _store.value(_keys[i], prefs[_keys[i]])
            var t = typeof prefs[_keys[i]]
            prefs[_keys[i]] = t === "number" ? Number(v) : t === "boolean" ? (v === true || v === "true") : v
        }
        for (var j = 0; j < _keys.length; ++j) prefs[_keys[j] + "Changed"].connect(_saver(_keys[j]))
    }
    // Only the key that changed is written: several Prefs objects may sit over the same store (the phone has one per window plus
    // stand-alone ones in tests), and a whole-group save from one of them would put its older copy of every other key back.
    function _saver(key) { return function () { if (_store) _store.setValue(key, prefs[key]) } }
    function save() {
        if (!_store) return
        for (var i = 0; i < _keys.length; ++i) _store.setValue(_keys[i], prefs[_keys[i]])
    }
}
