// SPDX-License-Identifier: MIT
import QtQuick
import "../components/Fmt.js" as Fmt

// Stand-in for abp::PlayerController: same property and method names, but it
// just advances a clock. Chapters are synthesised (the fixtures carry none).
QtObject {
    id: p
    property var library            // MockLibrary, set by MockMain

    property string bookId: ""
    property bool hasBook: false
    property string title: ""
    property string author: ""
    property string narrator: ""
    property url coverUrl: ""
    property string chapterTitle: ""
    property int chapterIndex: 0
    property int chapterCount: 0
    property double positionSec: 0
    property double serverPositionSec: -1  // the server marker (PlayerController::serverPositionSec): -1 = not drawn
    property string serverDevice: ""
    property double durationSec: 0
    property double chapterStartSec: 0
    property double chapterEndSec: 0
    property double rate: 1.0
    property double volume: 1.0            // 0..1 slider position
    property bool muted: false
    property bool playing: false
    property bool buffering: false
    property string error: ""              // like the real player: a failed load or output ("This book has no audio files.")
    property bool loading: false           // a load is in flight (true only while loadDelayMs > 0 or a test sets it)
    property int loadDelayMs: 0            // > 0: loadBook answers late, like the remote proxy (the core answers over a socket)
    property string failLoadWith: ""       // non-empty: the next load fails with this message
    property bool finished: false          // true from the end of the book until the next load, seek or play (like the real player)
    property string notice: ""
    property int sleepRemainingSec: 0
    // settings the real core applies (headset buttons, unplug, default speed); the mock only keeps them
    property string headsetMode: "chapter"
    property int skipBackSec: 15
    property int skipForwardSec: 30
    property bool pauseOnUnplug: true
    property double defaultRate: 0
    property int defaultSleepMinutes: 30
    // audiobook EQ (PlayerController::eqPreset): the mock keeps the choice, like the real core does for the output
    property string eqPreset: "off"
    property bool eqSupported: true
    property var eqPresets: [
        { id: "off", name: "Off", description: "No processing. The book sounds as recorded." },
        { id: "car", name: "Car", description: "Cuts road rumble and lifts speech above the noise, for the car and Android Auto." },
        { id: "voice", name: "Voice clarity", description: "Thins out muddiness and brings the narrator forward." },
        { id: "muffled", name: "Muffled recording", description: "Rescue for dull or boxy recordings: stronger mud cut and presence lift." },
        { id: "warm", name: "Warm narrator", description: "Adds body to thin voices and softens a harsh top end." },
        { id: "fast", name: "Fast listening", description: "Keeps consonants crisp at 2x speed and above." }
    ]

    property ListModel chapters: ListModel {}      // roles: title startSec endSec index
    property ListModel bookmarks: ListModel {}     // roles: title timeSec  (contract request: + addBookmark removeBookmark renameBookmark)

    property bool _sleepAtChapterEnd: false

    property string _pendingId: ""
    property Timer loadTimer: Timer { interval: p.loadDelayMs; onTriggered: { p.loading = false; var id = p._pendingId; p._pendingId = ""; p._load(id) } }
    function loadBook(id) {
        error = ""
        if (failLoadWith.length) { error = failLoadWith; failLoadWith = ""; return }
        if (loadDelayMs > 0) { _pendingId = id; loading = true; loadTimer.restart(); return }
        _load(id)
    }
    function _load(id) {
        var i = library.indexOfBook(id)
        if (i < 0) return
        var b = library.get(i)
        finished = false
        bookId = id; title = b.title; author = b.author; narrator = b.narrator
        coverUrl = b.coverUrl; durationSec = b.durationSec
        buildChapters(b.durationSec, b.title)
        bookmarks.clear()
        positionSec = b.progress > 0 && !b.isFinished ? b.progress * b.durationSec : 0
        hasBook = true
        updateChapter()
    }
    // continue between listening and reading: parked loads and silent adoption (the real player never reports an adoption nobody listened from)
    property int adoptions: 0
    property var adoptedFrom: []
    property bool adopted: false
    property double _restore: 0
    property int parkedLoads: 0           // loads that asked to stay paused (a tile tap); the real core plays after a plain loadBook from a UI
    function loadBookParked(id) { parkedLoads++; loadBook(id); playing = false }
    function adoptPosition(sec) {
        if (!hasBook || playing) return false
        if (!adopted) { adopted = true; _restore = positionSec }
        adoptedFrom = adoptedFrom.concat([sec]); ++adoptions
        _jump(sec)                              // adoption is not an explicit seek: the real player does not report it as one
        return true
    }
    function undoAdoption(prev) { adopted = false; _jump(prev) }
    function buildChapters(total, seed) {
        chapters.clear()
        var n = Math.max(6, Math.round(total / 2700)), h = Fmt.hash(seed), w = [], sum = 0, i
        for (i = 0; i < n; ++i) { var x = 0.6 + ((h >> (i % 20)) + i * 7) % 9 / 10; w.push(x); sum += x }
        var t = 0
        for (i = 0; i < n; ++i) {
            var len = total * w[i] / sum
            var name = i === 0 ? qsTr("Opening Credits") : i === n - 1 ? qsTr("Epilogue") : qsTr("Chapter %1").arg(i)
            chapters.append({ title: name, startSec: t, endSec: t + len, index: i })
            t += len
        }
        chapterCount = n
    }
    function updateChapter() {
        var i = 0
        while (i < chapters.count - 1 && chapters.get(i).endSec <= positionSec) ++i
        var c = chapters.get(i)
        if (i !== chapterIndex && _sleepAtChapterEnd && playing) { pause(); cancelSleep() }
        chapterIndex = i; chapterTitle = c.title
        chapterStartSec = c.startSec; chapterEndSec = c.endSec
        if (_sleepAtChapterEnd) sleepRemainingSec = Math.max(1, Math.round((c.endSec - positionSec) / rate))
    }
    function togglePlay() { playing ? pause() : play() }
    function play() { if (hasBook) { finished = false; playing = true } }
    function pause() { playing = false }
    signal seeked(real sec)
    signal positionChanged()                  // the real player's name for it (SeekUndo listens to this)
    onPositionSecChanged: positionChanged()
    function _jump(sec) { positionSec = Math.max(0, Math.min(durationSec, sec)); updateChapter() }
    function seek(sec) { finished = false; _jump(sec); seeked(positionSec) }
    function skip(sec) { seek(positionSec + sec) }
    function setRate(r) { rate = r }
    function setVolume(v) {
        if (isNaN(v)) return
        v = Math.max(0, Math.min(1, v))
        volume = v
        if (v > 0) muted = false      // raising the volume unmutes, like the real player
    }
    function setMuted(m) { muted = m }
    function toggleMute() { muted = !muted }
    function nextChapter() { seekToChapter(Math.min(chapterCount - 1, chapterIndex + 1)) }
    function prevChapter() {
        // like most players: first press restarts the chapter, second goes back
        if (positionSec - chapterStartSec > 3) seek(chapterStartSec)
        else seekToChapter(Math.max(0, chapterIndex - 1))
    }
    function seekToChapter(i) { seek(chapters.get(i).startSec) }
    function startSleep(minutes) { _sleepAtChapterEnd = false; sleepRemainingSec = minutes * 60 }
    function startSleepEndOfChapter() { _sleepAtChapterEnd = true; updateChapter() }
    function cancelSleep() { _sleepAtChapterEnd = false; sleepRemainingSec = 0 }
    // bookmarks stay sorted by time, like the server list
    function addBookmark() { addBookmarkAt(positionSec, qsTr("%1, %2").arg(chapterTitle).arg(Fmt.clock(positionSec - chapterStartSec))) }
    function addBookmarkAt(sec, name) {
        var i = 0
        while (i < bookmarks.count && bookmarks.get(i).timeSec <= sec) ++i
        bookmarks.insert(i, { title: name, timeSec: sec })
    }
    function removeBookmark(i) { if (i >= 0 && i < bookmarks.count) bookmarks.remove(i) }
    function renameBookmark(i, name) { if (i >= 0 && i < bookmarks.count && name.length) bookmarks.setProperty(i, "title", name) }

    property Timer tick: Timer {
        interval: 250; repeat: true; running: p.playing
        onTriggered: {
            p.positionSec = Math.min(p.durationSec, p.positionSec + 0.25 * p.rate)
            p.updateChapter()
            if (p.positionSec >= p.durationSec) { p.pause(); p.finished = true }
        }
    }
    property Timer sleepTick: Timer {
        interval: 1000; repeat: true
        running: p.sleepRemainingSec > 0 && !p._sleepAtChapterEnd
        onTriggered: {
            p.sleepRemainingSec = p.sleepRemainingSec - 1
            if (p.sleepRemainingSec <= 0) p.pause()
        }
    }
}
