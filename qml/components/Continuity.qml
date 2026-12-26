// SPDX-License-Identifier: MIT
import QtQuick

// Continue between listening and reading (docs/sync.md, "Listening and reading"). A title with an audiobook AND an ebook has one
// position per format; whichever was used most recently is the truth and the other format starts from it.
//
//   listen(id, autoplay, rate)   what Listen / Resume / a Home tile / openBook did before (load the book, maybe play), but when the
//                                ebook position is the most current one, the book is parked there (paused, never playing, nothing
//                                reported to the server) and a snackbar says so, with Undo.
//   togglePlay()                 the Play/Pause of every transport (transport bar, mini player, Now Playing, reader, Space): pausing and
//                                a book that is not eligible behave as before; PLAY on a paused book whose ebook position is the most
//                                current one first moves to the converted position (Undo notice), then plays. A second press while the
//                                position is being worked out is ignored.
//   read(id, ebookId, format)    opens the ebook in the reader (the caller shows the reader page); when the audio position is the most
//                                current one the reader opens at the matching text place (not saved until the user reads on), with Undo.
//
// Everything is asynchronous and fails soft: the conversion needs the word map (BookBridge) and may take a few seconds the first time;
// when it does not work out (no word map, a gap in the map, no server, timeout) Listen plays and Read opens exactly as before.
// A playing book is never moved, and a reader the user has already turned a page in is never moved.
QtObject {
    id: root
    property QtObject player
    property QtObject reader
    property QtObject library
    property QtObject cross                 // CrossFormatService (or its remote proxy); null: the feature is absent
    property var notify: null               // function(text, actionText, callback): the window's snackbar
    property int timeoutMs: 8000            // how long Listen waits for the conversion before it just plays

    readonly property bool active: !!cross && cross.enabled !== false && !!reader && !!player && !!library
    property string lastLoadId: ""          // the last book a load was asked for (Try again after a failed load); the shells' own loads set it too
    property int _seq: 0
    property var _reqs: ({})                // tag -> request
    property var _waiters: []               // {id, cb, until}: waiting for a book to finish loading
    property int _rev: 0                    // bumped whenever _reqs changes (a var property does not notify for in-place edits)
    property var _readAdopt: null           // the Read request whose adoptLocation the reader accepted

    function _eligible(id) {
        if (!active || !id) return false
        if (typeof library.isEbookOnly === "function" && library.isEbookOnly(id)) return false
        if (typeof library.hasEbook === "function" && !library.hasEbook(id)) return false
        if (reader.configured === false) return false           // no ebook sync server: no word map, nothing to convert with
        return true
    }
    function _loaded(id) { return player.hasBook && player.bookId === id }
    function _say(text, action, cb) { if (notify) notify(text, action, cb) }
    function _forget(req) {
        req.done = true
        var r = _reqs
        for (var k in r) if (r[k] === req) delete r[k]
        _rev++
    }
    function _whenLoaded(id, cb) {
        if (_loaded(id)) { cb(); return }
        var w = _waiters.slice()
        w.push({ id: id, cb: cb, until: Date.now() + 15000 })
        _waiters = w
    }

    // ------------------------------------------------------------------ Listen
    // playAfterAdopt: the user asked to PLAY (a transport button), so the book plays from the converted position; Listen, Resume and a
    // tile only park it there (the user sees where it landed first).
    function listen(id, autoplay, rate, playAfterAdopt) {
        lastLoadId = id
        var req = { kind: "listen", id: id, autoplay: autoplay !== false, rate: rate || 0, loadStarted: false, done: false, deadline: Date.now() + timeoutMs,
                    playAfter: playAfterAdopt === true }
        if (_loaded(id) && player.playing) return                 // it is playing: nothing to resume, never move it
        if (!_eligible(id)) { _plain(req); return }
        var tag = "listen:" + (++_seq)
        _reqs[tag] = req
        _rev++
        cross.resolve(id, tag)
    }
    // A Listen or a Play is working out where to start (up to timeoutMs): the play buttons show a spinner meanwhile (R3U-1)
    readonly property bool pending: { _rev; for (var k in _reqs) { var r = _reqs[k]; if (r && !r.done && r.kind === "listen") return true } return false }
    function _pendingFor(id) {
        for (var k in _reqs) { var r = _reqs[k]; if (r && !r.done && r.kind === "listen" && r.id === id) return true }
        return false
    }
    function togglePlay() {
        if (!player || !player.hasBook) return
        var id = player.bookId
        if (player.playing || !_eligible(id)) { player.togglePlay(); return }
        if (_pendingFor(id)) return                               // already working out where to start
        listen(id, true, 0, true)
    }
    // The old behaviour: load the book when it is not loaded, then play.
    function _plain(req) {
        _forget(req)
        var id = req.id
        if (!_loaded(id) && !req.loadStarted) {
            // not autoplay: a plain loadBook from a UI makes the core play the title once loaded, so park it
            lastLoadId = id
            if (!req.autoplay && typeof player.loadBookParked === "function") player.loadBookParked(id)
            else player.loadBook(id)
            if (req.rate > 0) player.setRate(req.rate)
            req.loadStarted = true
            if (req.autoplay) player.play()
        } else if (req.autoplay) {
            _whenLoaded(id, function () { player.play() })
        }
    }
    function _ensureParked(req) {
        if (_loaded(req.id) || req.loadStarted) return
        lastLoadId = req.id
        if (typeof player.loadBookParked === "function") player.loadBookParked(req.id)
        else player.loadBook(req.id)
        if (req.rate > 0) player.setRate(req.rate)
        req.loadStarted = true
    }
    function _adoptAudio(req, res) {
        if (req.done) return
        _forget(req)
        if (player.playing) return                                // never move the position while the book plays
        var prev = player.positionSec
        if (Math.abs(res.sec - prev) < 5) { if (req.playAfter) player.play(); return }   // already there
        player.adoptPosition(res.sec)
        var id = req.id
        var text = res.chapter && res.chapter.length ? qsTr("Resumed from where you stopped reading (%1)").arg(res.chapter)
                                                      : qsTr("Resumed from where you stopped reading")
        _say(text, qsTr("Undo"), function () {
            player.undoAdoption(prev)
            if (cross) cross.decline(id, "ebook")
        })
        if (req.playAfter) player.play()
    }

    // ------------------------------------------------------------------ Read
    // The caller shows the reader page; this opens the book and, when it applies, moves it to where the user stopped listening.
    function read(id, ebookId, format) {
        reader.openEbookItem(ebookId, format)
        if (!_eligible(id)) return
        var req = { kind: "read", id: id, ebookId: ebookId, done: false, deadline: Date.now() + 20000 }
        var tag = "read:" + (++_seq)
        _reqs[tag] = req
        _rev++
        cross.resolve(id, tag)
    }

    // ------------------------------------------------------------------ answers
    function _onResolved(tag, r) {
        var req = _reqs[tag]
        if (!req || req.done) return
        delete _reqs[tag]
        _rev++
        if (req.kind === "listen") {
            if (!(r.convert && r.winner === "ebook")) { _plain(req); return }
            _ensureParked(req)                                    // the book loads while the position is worked out; it will not start by itself
            req.convTag = "conv:" + (++_seq)
            _reqs[req.convTag] = req
            _rev++
            reader.convertPosition(req.convTag, req.id, true, r.ebookLocation, 0)
        } else {
            if (!(r.convert && r.winner === "audio")) { _forget(req); return }
            req.convTag = "conv:" + (++_seq)
            _reqs[req.convTag] = req
            _rev++
            reader.convertPosition(req.convTag, req.id, false, "", r.audioSec)
        }
    }
    function _onConverted(token, res) {
        var req = _reqs[token]
        if (!req || req.done) return
        delete _reqs[token]
        _rev++
        if (req.kind === "listen") {
            if (!res.ok) { _plain(req); return }
            _whenLoaded(req.id, function () { _adoptAudio(req, res) })
        } else {
            _forget(req)
            if (!res.ok) return
            _readAdopt = req                                      // (the reader announces an adoption from inside the call when its book is already open)
            if (!reader.adoptLocation(req.ebookId, res.cfi, res.chapter || "")) _readAdopt = null
        }
    }
    function _onLocationAdopted(chapter) {
        var req = _readAdopt
        _readAdopt = null
        if (!req) return
        var id = req.id
        _say(qsTr("Opened where you stopped listening"), qsTr("Undo"), function () {
            if (reader) reader.restoreOwnLocation()
            if (cross) cross.decline(id, "audio")
        })
    }

    property Connections _crossConn: Connections {
        target: root.cross
        ignoreUnknownSignals: true
        function onResolved(tag, result) { root._onResolved(tag, result) }
    }
    property Connections _readerConn: Connections {
        target: root.reader
        ignoreUnknownSignals: true
        function onPositionConverted(token, result) { root._onConverted(token, result) }
        function onLocationAdopted(chapter) { root._onLocationAdopted(chapter) }
    }

    // Waits for loads and gives up on conversions that take too long (then Listen simply plays).
    property Timer _tick: Timer {
        interval: 100
        repeat: true
        running: { root._rev; return root._waiters.length > 0 || Object.keys(root._reqs).length > 0 }
        onTriggered: {
            var now = Date.now(), keep = [], fire = []
            for (var i = 0; i < root._waiters.length; ++i) {
                var w = root._waiters[i]
                if (root._loaded(w.id)) fire.push(w)
                else if (now < w.until) keep.push(w)
            }
            root._waiters = keep
            for (var j = 0; j < fire.length; ++j) fire[j].cb()
            var seen = []
            for (var k in root._reqs) {
                var req = root._reqs[k]
                if (!req || req.done || seen.indexOf(req) >= 0) continue
                seen.push(req)
                if (now > req.deadline) {
                    if (req.kind === "listen") root._plain(req)
                    else root._forget(req)
                }
            }
        }
    }
}
