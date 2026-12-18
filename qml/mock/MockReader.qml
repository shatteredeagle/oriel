// SPDX-License-Identifier: MIT
import QtQuick

// Stand-in for abp::ReaderController: same names, no EPUB. Pages are three canned paragraphs per chapter; "audio" is a
// page number the tests (or the render harness) move with audioAt(chapter, page).
QtObject {
    id: r
    property string serverUrl: ""
    property string user: ""
    property bool configured: serverUrl.length > 0 && user.length > 0
    property string connectionStatus: ""
    property bool available: false        // the Read Along button shows when this is true
    property string status: ""
    property bool busy: false
    property bool isOpen: false
    readonly property bool nativePage: false
    property string bookTitle: qsTr("The Tiny Test Book")
    property string chapterTitle: toc[chapterSpine - 1] ? toc[chapterSpine - 1].title : ""
    property int chapterSpine: 1
    property var toc: [{ title: "One", level: 0, spine: 1, fragment: "" }, { title: "Two", level: 0, spine: 2, fragment: "" }, { title: "Late in Two", level: 1, spine: 2, fragment: "late" }]
    property int page: 0
    property int pageCount: 3
    property bool following: true
    property bool ebookOnly: false         // an ebook item without audio
    property real readProgress: 0.25
    property var openedItems: []
    property bool _loaded: false
    property bool canPlayFromHere: isOpen
    property bool highlight: true
    property real fontSize: 13
    property string fontFamily: "serif"
    property string theme: "auto"
    property bool systemDark: false
    property color pageColor: theme === "dark" || (theme === "auto" && systemDark) ? "#1d1e20" : theme === "sepia" ? "#f3ead7" : "#fdfdfc"
    property color textColor: theme === "dark" || (theme === "auto" && systemDark) ? "#d9d9d6" : "#1c1c1c"
    property int revision: 0
    property string pageText: qsTr("Chapter %1, page %2. Mr. Alder opened the door. “Is anyone here?” he asked.").arg(chapterSpine).arg(page + 1)
    property int audioChapter: 1
    property int audioPage: 0
    property var requestedSeeks: []
    property int opens: 0
    property int closes: 0
    property var viewport: [0, 0, 1]
    signal seekRequested(double sec)

    // stand-in for abp::TtsReader ("Listen to any ebook"); the tests drive it with sentenceDone()
    property QtObject tts: QtObject {
        id: tts
        property bool available: true
        property string state: "stopped"
        readonly property bool active: state !== "stopped"
        readonly property bool speaking: state === "speaking"
        readonly property bool paused: state === "paused"
        property real rate: 0
        property string voice: "Ada"
        property var voices: ["Ada", "Grace"]
        property bool stopAtChapterEnd: false
        property string error: ""
        property int sentence: -1
        property int starts: 0
        function start() { if (!r.isOpen || !r.ebookOnly) return; ++starts; sentence = 0; state = "speaking" }
        function pause() { if (state === "speaking") state = "paused" }
        function resume() { if (state === "paused") state = "speaking" }
        function toggle() { if (state === "stopped") start(); else if (state === "speaking") pause(); else resume() }
        function stop() { state = "stopped"; sentence = -1 }
        function sentenceDone() { if (state === "speaking") ++sentence }
    }
    // the real reader stops speech when the user turns a page
    onPageChanged: tts.stop()
    onChapterSpineChanged: tts.stop()

    property string _playerBook: ""        // what the player has loaded, kept while a plain ebook is open
    property string _ebookId: ""
    function probe(id) {
        _playerBook = id
        if (ebookOnly && (id.length === 0 || isOpen)) return
        ebookOnly = false; available = id.length > 0 && id !== "none"
    }
    function openEbookItem(id, format) {
        openedItems = openedItems.concat([id + ":" + format])
        _ebookId = id
        ebookOnly = true; available = false; following = false
        chapterSpine = 1; page = 0
        _loaded = format === "epub"
        if (_loaded) isOpen = true
        else status = qsTr("Oriel reads EPUB books only; this one is a %1.").arg(format.toUpperCase())
    }
    function openReader() {
        if (ebookOnly) { isOpen = _loaded; ++opens; return }
        isOpen = true; following = true; chapterSpine = audioChapter; page = audioPage; ++opens
    }
    function closeReader() {
        if (isOpen) ++closes
        isOpen = false
        // reading the loaded book as a plain ebook dropped Read Along; closing brings it back
        if (ebookOnly && _playerBook.length > 0 && _playerBook === _ebookId) { ebookOnly = false; available = true }
    }
    function setViewport(w, h, dpr) { viewport = [w, h, dpr] }
    function nextPage() {
        if (page + 1 < pageCount) page++
        else if (chapterSpine < 2) { chapterSpine = 2; page = 0 }
        userMoved()
    }
    function prevPage() {
        if (page > 0) page--
        else if (chapterSpine > 1) { chapterSpine = 1; page = pageCount - 1 }
        userMoved()
    }
    function userMoved() { if (ebookOnly) { ++revision; return } following = chapterSpine === audioChapter && page === audioPage; ++revision }
    function goToToc(i) { chapterSpine = toc[i].spine; page = 0; userMoved() }
    // the audio reaches a page; follow mode goes there
    function audioAt(chapter, p) {
        audioChapter = chapter; audioPage = p
        if (following && isOpen) { chapterSpine = chapter; page = p; ++revision }
    }
    function jumpToAudio() { following = true; chapterSpine = audioChapter; page = audioPage; ++revision }
    function playFromHere() { requestedSeeks = requestedSeeks.concat([chapterSpine * 1000 + page]); following = true; audioChapter = chapterSpine; audioPage = page; seekRequested(chapterSpine * 1000 + page) }
    function stepFont(d) { fontSize = Math.max(8, Math.min(40, fontSize + d)) }
    function saveServer(u, name, pw) { serverUrl = u; user = name }
    function clearServer() { serverUrl = ""; user = ""; available = false }
    function testConnection() { connectionStatus = qsTr("Connected.") }
}
