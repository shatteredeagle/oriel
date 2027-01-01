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
    property bool chapterLoading: false
    readonly property bool failed: !isOpen && !busy && status.length > 0 && _format === "epub"
    property int retries: 0
    function retry() { ++retries; status = ""; if (_ebookId.length) openEbookItem(_ebookId, _format) }
    property string _format: "epub"
    property bool isOpen: false
    readonly property bool nativePage: false
    property string bookTitle: qsTr("The Tiny Test Book")
    property string chapterTitle: toc[chapterSpine - 1] ? toc[chapterSpine - 1].title : ""
    property int chapterSpine: 1
    property bool frontMatter: false
    property bool canGoToStart: false
    function goToStart() { _note("goToStart"); chapterSpine = 1; page = 0; frontMatter = false; canGoToStart = false; userMoved() }
    property var toc: [{ title: "One", level: 0, spine: 1, fragment: "" }, { title: "Two", level: 0, spine: 2, fragment: "" }, { title: "Late in Two", level: 1, spine: 2, fragment: "late" }]
    property int page: 0
    property int pageCount: 3
    property bool following: true
    property bool audioInGap: false        // follow mode: the audio is in a stretch the word map does not cover
    property bool ebookOnly: false         // an ebook item without audio
    property real readProgress: 0.25
    property var openedItems: []
    property bool _loaded: false
    property bool canPlayFromHere: isOpen
    property bool highlight: true
    property real fontSize: 13
    property string fontFamily: "serif"
    property string theme: "auto"
    property int lineHeight: 135
    property bool systemDark: false
    property color pageColor: theme === "dark" || (theme === "auto" && systemDark) ? "#1d1e20" : theme === "sepia" ? "#f3ead7" : "#fdfdfc"
    property color textColor: theme === "dark" || (theme === "auto" && systemDark) ? "#d9d9d6" : "#1c1c1c"
    property int revision: 0
    // the first sentence is what the tests look for; the rest is filler so renders look like a page
    property string pageText: qsTr("Chapter %1, page %2. Mr. Alder opened the door. “Is anyone here?” he asked.").arg(chapterSpine).arg(page + 1) + "\n\n" + filler
    readonly property string filler: qsTr("The hall was cold and smelled of lamp oil and old paper. Somewhere above him a floorboard settled, and he stood still for the length of a breath, listening. Nothing answered. He set his hat on the table by the stairs, the way he had done every evening for eleven years, and found that his hand was not quite steady.\n\n“It is only the house,” he told himself, and was not comforted. The clock on the landing had stopped at a quarter past four. He wound it, as he always did, and it began again as though nothing had happened, and that was somehow worse.\n\nBy the time the kettle boiled the light in the windows had gone from grey to blue. He drank his tea standing, looking at the garden, at the pear tree his wife had planted the year they came, and thought about the letter in his coat pocket that he had not yet opened.")
    property int audioChapter: 1
    property int audioPage: 0
    property var requestedSeeks: []
    property int opens: 0
    property int closes: 0
    property var viewport: [0, 0, 1]
    signal seekRequested(double sec)
    // continue between listening and reading (the real reader converts through the word map; here the answer is scripted)
    signal positionConverted(string token, var result)
    signal locationAdopted(string chapter)
    property var conversions: []            // {token, absId, toAudio, cfi, sec} of every convertPosition call
    property var convertAnswer: ({ ok: true, sec: 1234, cfi: "epubcfi(/6/6!/4/2/1:0)", chapter: "Chapter 7" })
    property bool convertManually: false    // true: the test calls answerConversion() itself
    property var adoptedAt: []              // cfi of every accepted adoptLocation
    property int ownRestores: 0
    property int userNavs: 0
    function convertPosition(token, absId, toAudio, cfi, sec) {
        conversions = conversions.concat([{ token: token, absId: absId, toAudio: toAudio, cfi: cfi, sec: sec }])
        if (!convertManually) answerConversion(token)
    }
    function answerConversion(token) { var t = token; Qt.callLater(function () { positionConverted(t, convertAnswer) }) }
    function adoptLocation(id, cfi, chapter) {
        if (!ebookOnly || id !== _ebookId || userNavs > 0) return false
        adoptedAt = adoptedAt.concat([cfi])
        chapterSpine = 2; page = 0
        locationAdopted(chapter)
        return true
    }
    function restoreOwnLocation() { ++ownRestores; chapterSpine = 1; page = 0 }
    signal externalLinkRequested(string url)
    signal footnoteRequested(string text)
    signal highlightActivated(string id)

    // ---- search: every page of the canned book says "door"
    property string searchQuery: ""
    property var searchResults: []
    property bool searchRunning: false
    property int searchCount: searchResults.length
    property int searchCurrent: -1
    property bool searchTruncated: false
    function search(q) {
        searchQuery = q; searchCurrent = -1
        var out = []
        if (q.trim().toLowerCase() === "door")
            for (var c = 1; c <= 2; ++c) for (var p = 0; p < 3; ++p)
                out.push({ index: out.length, spine: c, chapter: toc[c - 1].title, offset: p, html: "Mr. Alder opened the <b>door</b>. “Is anyone here?”" })
        searchResults = out
    }
    function clearSearch() { searchQuery = ""; searchResults = []; searchCurrent = -1 }
    function goToMatch(i) {
        if (i < 0 || i >= searchResults.length) return
        searchCurrent = i; chapterSpine = searchResults[i].spine; page = searchResults[i].offset; userMoved()
    }
    function nextMatch() { if (searchCount) goToMatch((searchCurrent + 1) % searchCount) }
    function prevMatch() { if (searchCount) goToMatch((searchCurrent - 1 + searchCount) % searchCount) }

    // ---- selection
    property bool hasSelection: false
    property string selectedText: ""
    property rect selectionRect: Qt.rect(30, 60, 90, 20)
    property var selectionLog: []
    property string copied: ""
    function beginSelection(x, y) { selectionLog = selectionLog.concat(["begin"]); hasSelection = false }
    function extendSelection(x, y) { selectionLog = selectionLog.concat(["extend"]); hasSelection = true; selectedText = "opened the door" }
    function selectWordAt(x, y) { selectionLog = selectionLog.concat(["word"]); hasSelection = true; selectedText = "door" }
    function selectSentenceAt(x, y) { selectionLog = selectionLog.concat(["sentence"]); hasSelection = true; selectedText = "Mr. Alder opened the door." }
    function clearSelection() { hasSelection = false; selectedText = "" }
    function copySelection() { if (!hasSelection) return false; copied = selectedText; return true }

    // ---- links
    property bool canGoBack: false
    property int backs: 0
    property int footnoteJumps: 0
    property var openedExternal: []
    property bool tapHandled: false
    property var taps: []
    function tapAt(x, y) { taps = taps.concat([[x, y]]); return tapHandled }
    function goBack() { ++backs; canGoBack = false }
    function jumpToFootnote() { ++footnoteJumps; canGoBack = true }
    function openExternal(url) { if (url.indexOf("http") !== 0) return false; openedExternal = openedExternal.concat([url]); return true }

    // ---- bookmarks and highlights
    property bool canAnnotate: isOpen
    property var bookmarks: []
    property var highlights: []
    property bool pageBookmarked: { for (var i = 0; i < bookmarks.length; ++i) if (bookmarks[i].spine === chapterSpine && bookmarks[i].off === page) return true; return false }
    property int bookmarkJumps: 0
    function toggleBookmark() {
        if (pageBookmarked) { bookmarks = bookmarks.filter(function (b) { return !(b.spine === chapterSpine && b.off === page) }); return }
        bookmarks = bookmarks.concat([{ id: "b" + bookmarks.length, chapter: chapterTitle, snippet: pageText.substring(0, 40), spine: chapterSpine, off: page }])
    }
    function goToBookmark(id) { for (var i = 0; i < bookmarks.length; ++i) if (bookmarks[i].id === id) { chapterSpine = bookmarks[i].spine; page = bookmarks[i].off; ++bookmarkJumps; canGoBack = true } }
    property var _removed: ({})
    function removeBookmark(id) { for (var i = 0; i < bookmarks.length; ++i) if (bookmarks[i].id === id) _removed[id] = { kind: "b", item: bookmarks[i] }; bookmarks = bookmarks.filter(function (b) { return b.id !== id }) }
    function restoreRemoved(id) {
        var r = _removed[id]; if (!r) return
        if (r.kind === "b") bookmarks = bookmarks.concat([r.item]); else highlights = highlights.concat([r.item])
        delete _removed[id]
    }
    function addHighlight(note) {
        if (!hasSelection) return ""
        var id = "h" + highlights.length
        highlights = highlights.concat([{ id: id, chapter: chapterTitle, text: selectedText, note: note || "", spine: chapterSpine, off: page }])
        clearSelection()
        return id
    }
    function removeHighlight(id) { for (var i = 0; i < highlights.length; ++i) if (highlights[i].id === id) _removed[id] = { kind: "h", item: highlights[i] }; highlights = highlights.filter(function (h) { return h.id !== id }) }
    function setHighlightNote(id, note) { highlights = highlights.map(function (h) { if (h.id === id) h.note = note; return h }) }
    function goToHighlight(id) { for (var i = 0; i < highlights.length; ++i) if (highlights[i].id === id) { chapterSpine = highlights[i].spine; page = highlights[i].off } }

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
    function currentEbookId() { return _ebookId }
    function probe(id) {
        _playerBook = id
        if (ebookOnly && (id.length === 0 || isOpen)) return
        ebookOnly = false; available = id.length > 0 && id !== "none"
    }
    function openEbookItem(id, format) {
        openedItems = openedItems.concat([id + ":" + format])
        _ebookId = id; _format = format
        status = ""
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
    // ---- layout modes (the real engine does the work: see tests/reader/tst_modes.cpp; here the calls are only recorded)
    property string layoutMode: "paged"
    property bool modesEnabled: false
    property string pageTurnAnimation: "none"
    property bool startChaptersOnRight: false
    property bool rtl: false                // right-to-left book: the arrow keys and swipes are mirrored by the views
    function autoScrollSelection(x, y) { _note("autoScroll:" + Math.round(y)); return _scroll(y < 0 ? -40 : 40) }
    readonly property real spreadMinWidth: 860
    property string effectiveMode: !modesEnabled ? "paged" : layoutMode === "spread" && viewport[0] < spreadMinWidth ? "paged" : layoutMode
    property real scrollPosition: 0
    property real scrollSize: 0.25
    property var moves: []                  // names of the chapter/book moves and scroll calls, in order
    function _note(n) { moves = moves.concat([n]) }
    function scrollBy(px) { _note("scrollBy:" + px); return _scroll(px) }
    function _scroll(px) {
        var np = Math.max(0, Math.min(1, scrollPosition + px / 2000))
        var moved = np !== scrollPosition
        scrollPosition = np; ++revision
        return moved
    }
    function scrollLines(n) { _note("scrollLines:" + n); _scroll(n * 20) }
    function scrollToFraction(f) { _note("scrollToFraction:" + f.toFixed(2)); scrollPosition = f; ++revision }
    function atChapterEnd() { return page + 1 >= pageCount }
    function atChapterStart() { return page === 0 }
    function nextChapter() { _note("nextChapter"); if (chapterSpine < 2) { chapterSpine = 2; page = 0; userMoved() } }
    function prevChapter() { _note("prevChapter"); if (page > 0) page = 0; else if (chapterSpine > 1) { chapterSpine = 1; page = 0 } userMoved() }
    function chapterStart() { _note("chapterStart"); page = 0; userMoved() }
    function chapterEnd() { _note("chapterEnd"); page = pageCount - 1; userMoved() }
    function bookStart() { _note("bookStart"); chapterSpine = 1; page = 0; userMoved() }
    function bookEnd() { _note("bookEnd"); chapterSpine = 2; page = pageCount - 1; userMoved() }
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
    function userMoved() { ++userNavs; if (ebookOnly) { ++revision; return } following = chapterSpine === audioChapter && page === audioPage; ++revision }
    function goToToc(i) { chapterSpine = toc[i].spine; page = 0; userMoved() }
    // the audio reaches a page; follow mode goes there
    function audioAt(chapter, p) {
        audioChapter = chapter; audioPage = p
        if (following && isOpen) { chapterSpine = chapter; page = p; ++revision }
    }
    function jumpToAudio() { following = true; chapterSpine = audioChapter; page = audioPage; ++revision }
    function playFromHere() { requestedSeeks = requestedSeeks.concat([chapterSpine * 1000 + page]); following = true; audioChapter = chapterSpine; audioPage = page; seekRequested(chapterSpine * 1000 + page) }
    function stepFont(d) { fontSize = Math.max(8, Math.min(40, fontSize + d)) }
    property bool managedByServer: false
    function saveServer(u, name, pw) { serverUrl = u; user = name; managedByServer = false }
    function clearServer() { serverUrl = ""; user = ""; available = false; managedByServer = false }
    function testConnection() { connectionStatus = qsTr("Connected.") }
}
