// SPDX-License-Identifier: MIT
// Reader features: search, selection and copy, links and footnotes, bookmarks and highlights.
#include "annotation_store.h"
#include "book_search.h"
#include "cfi.h"
#include "chapter_document.h"
#include "reader_controller.h"
#include <QClipboard>
#include <QFile>
#include <QGuiApplication>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static QByteArray fixture(const char *n)
{
    QFile f(QStringLiteral(ABP_FIXTURES_DIR "/") + QString::fromLatin1(n));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

struct MemStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

class TstFeatures : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    std::unique_ptr<EpubBook> m_book;

    void makeReader(const QString &annots = QString())
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        o.annotationsPath = annots.isEmpty() ? m_dir.filePath(QStringLiteral("a%1.json").arg(QRandomGenerator::global()->generate())) : annots;
        m_r = std::make_unique<ReaderController>(o);
        m_r->setViewport(260, 160, 1);
    }
    void open(const QString &id = QStringLiteral("item-1"), const QString &startCfi = {})
    {
        m_r->openEbookItem(id, QStringLiteral("epub"));
        m_r->onEbookData(id, fixture("links.epub"), startCfi);
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
    void waitSearch() { QTRY_VERIFY_WITH_TIMEOUT(!m_r->searchRunning(), 8000); }
    // page the reader shows contains this offset
    bool onPage(int off) { return !m_r->offsetRect(off).isEmpty(); }
    // first chapter link whose href contains this text, in spine item `spine` (built apart from the reader)
    ChapterDocument::Link linkTo(int spine, const QString &part, std::unique_ptr<ChapterDocument> *keep)
    {
        *keep = ChapterDocument::build(*m_book, spine, RenderOptions());
        for (const auto &l : (*keep)->links())
            if (l.href == part || (!part.endsWith(QLatin1String(".xhtml")) && l.href.contains(part))) return l;
        return {};
    }
    // turns pages inside the chapter until the offset is on the page; the reader's layout is the real one
    bool showOffset(int spine, int off)
    {
        m_r->goToToc(spine - 1);
        if (m_r->chapterSpine() != spine) return false;
        for (int i = 0; i < 80 && !onPage(off); ++i) m_r->nextPage();
        return onPage(off);
    }
private slots:
    void initTestCase() { m_book = EpubBook::open(fixture("links.epub")); QVERIFY(m_book); }

    void searchFindsCaseInsensitively();
    void searchShortQueryFindsNothing();
    void searchNeverBlocks();
    void searchJumpAndNextPrev();
    void searchHitSurvivesRelayout();
    void searchHighlightsThePage();

    void selectionByDrag();
    void selectionWordAndSentence();
    void selectionCopies();
    void selectionClearedByPageTurn();

    void linksAreRecorded();
    void internalLinkJumpsAndGoesBack();
    void sameFileLink();
    void footnoteOpensPopup();
    void externalLinkAsksFirst();
    void unknownLinksDoNothing();

    void bookmarkToggles();
    void bookmarkSurvivesRelayoutAndRestart();
    void highlightSavedAndDrawn();
    void highlightSurvivesRelayoutAndRestart();
    void highlightNoteAndRemove();
    void storeFileFormat();
};

// ------------------------------------------------------------------ search

void TstFeatures::searchFindsCaseInsensitively()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("LANTERN"));
    waitSearch();
    QVERIFY(m_r->searchCount() >= 6);
    const QVariantList res = m_r->searchResults();
    QCOMPARE(res.size(), m_r->searchCount());
    bool sawCaps = false, sawLower = false;
    QSet<int> spines;
    for (const QVariant &v : res) {
        const QVariantMap m = v.toMap();
        spines << m.value(QStringLiteral("spine")).toInt();
        const QString html = m.value(QStringLiteral("html")).toString();
        QVERIFY2(html.contains(QLatin1String("<b>")), qPrintable(html));
        QVERIFY(!m.value(QStringLiteral("chapter")).toString().isEmpty());
        const int a = html.indexOf(QLatin1String("<b>")) + 3, b = html.indexOf(QLatin1String("</b>"));
        const QString hit = html.mid(a, b - a);
        QCOMPARE(hit.toLower(), QStringLiteral("lantern"));
        (hit == QLatin1String("Lantern") ? sawCaps : sawLower) = true;
    }
    QVERIFY(sawCaps && sawLower);
    QVERIFY(spines.contains(1) && spines.contains(2) && spines.contains(3));
    QVERIFY(!spines.contains(0));       // the non-linear nav document is not part of the text
}

void TstFeatures::searchShortQueryFindsNothing()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("a"));
    waitSearch();
    QCOMPARE(m_r->searchCount(), 0);
    m_r->search(QStringLiteral("zzzqqq no such words"));
    waitSearch();
    QCOMPARE(m_r->searchCount(), 0);
    QVERIFY(!m_r->searchTruncated());
}

void TstFeatures::searchNeverBlocks()
{
    // 400 chapters of 200 kB each, one-millisecond slices: the loop must give control back many times.
    QVector<int> spines;
    for (int i = 0; i < 400; ++i) spines << i;
    const QString chunk = QStringLiteral("the quick brown fox jumps over the lazy dog and then lies down. ").repeated(3000);
    BookSearch s;
    int calls = 0;
    qint64 longestGap = 0;
    QElapsedTimer sinceTick;
    sinceTick.start();
    QTimer ticker;                      // a stand-in for the GUI: it must keep ticking while the search runs
    int ticks = 0;
    connect(&ticker, &QTimer::timeout, this, [&] { longestGap = qMax(longestGap, sinceTick.restart()); ++ticks; });
    ticker.start(5);
    QSignalSpy done(&s, &BookSearch::finished);
    s.start(spines, [&](int i) { ++calls; return i % 50 == 0 ? chunk + QStringLiteral(" the Rare Word") : chunk; }, QStringLiteral("rare WORD"), 200, 5);
    QVERIFY(s.running());               // start() returned at once, nothing scanned yet
    QCOMPARE(calls, 0);
    QTRY_VERIFY_WITH_TIMEOUT(done.size() == 1, 20000);
    QCOMPARE(calls, 400);
    QCOMPARE(s.hits().size(), 8);       // every 50th chapter
    QVERIFY2(ticks > 3, qPrintable(QString::number(ticks)));
    QVERIFY2(longestGap < 400, qPrintable(QString::number(longestGap)));
    // cancel stops it
    s.start(spines, [&](int) { return chunk; }, QStringLiteral("never present"), 10, 5);
    s.cancel();
    QVERIFY(!s.running());
}

void TstFeatures::searchJumpAndNextPrev()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("lantern"));
    waitSearch();
    const int n = m_r->searchCount();
    QVERIFY(n > 3);
    QCOMPARE(m_r->searchCurrent(), -1);
    m_r->nextMatch();                   // from the first page: the first match at or after it
    QCOMPARE(m_r->searchCurrent(), 0);
    auto where = [&](int i) { return m_r->searchResults().at(i).toMap(); };
    auto check = [&](int i) {
        const QVariantMap m = where(i);
        QCOMPARE(m_r->chapterSpine(), m.value(QStringLiteral("spine")).toInt());
        QVERIFY2(onPage(m.value(QStringLiteral("offset")).toInt()), "the match is on the visible page");
    };
    check(0);
    m_r->nextMatch();
    QCOMPARE(m_r->searchCurrent(), 1);
    check(1);
    m_r->prevMatch();
    QCOMPARE(m_r->searchCurrent(), 0);
    m_r->prevMatch();                   // wraps to the last match
    QCOMPARE(m_r->searchCurrent(), n - 1);
    check(n - 1);
    m_r->nextMatch();                   // and round again
    QCOMPARE(m_r->searchCurrent(), 0);
    m_r->goToMatch(3);
    check(3);
    QVERIFY(!m_r->following());
    m_r->clearSearch();
    QCOMPARE(m_r->searchCount(), 0);
    QCOMPARE(m_r->searchCurrent(), -1);
}

void TstFeatures::searchHitSurvivesRelayout()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("lantern"));
    waitSearch();
    m_r->goToMatch(4);
    const int off = m_r->searchResults().at(4).toMap().value(QStringLiteral("offset")).toInt();
    const int pageBefore = m_r->page(), countBefore = m_r->pageCount();
    m_r->setFontSize(22);
    QVERIFY(m_r->pageCount() != countBefore || m_r->page() != pageBefore);
    QCOMPARE(m_r->searchCurrent(), 4);
    m_r->goToMatch(4);
    QVERIFY(onPage(off));
}

void TstFeatures::searchHighlightsThePage()
{
    makeReader();
    open();
    const QImage plain = m_r->renderPage();
    m_r->search(QStringLiteral("lantern"));
    waitSearch();
    m_r->goToMatch(0);
    const QImage marked = m_r->renderPage();
    QVERIFY(marked != plain);
    m_r->clearSearch();
    m_r->goToToc(0);
    m_r->goToMatch(0);                  // no results any more: nothing happens
    QCOMPARE(m_r->renderPage(), plain);
}

// ------------------------------------------------------------------ selection

void TstFeatures::selectionByDrag()
{
    makeReader();
    open();
    m_r->goToToc(0);
    m_r->nextPage();
    const int a = m_r->offsetRect(0).isEmpty() ? 0 : 0;
    Q_UNUSED(a)
    // find two characters on the page
    int first = -1, last = -1;
    for (int off = 0; off < 4000; ++off)
        if (!m_r->offsetRect(off).isEmpty()) { if (first < 0) first = off; last = off; }
    QVERIFY(first >= 0 && last > first + 20);
    const QRectF r1 = m_r->offsetRect(first + 4), r2 = m_r->offsetRect(first + 14);
    QVERIFY(!m_r->hasSelection());
    m_r->beginSelection(r1.left() + 1, r1.center().y());
    QVERIFY(!m_r->hasSelection());      // a press alone selects nothing
    m_r->extendSelection(r2.left() + 1, r2.center().y());
    QVERIFY(m_r->hasSelection());
    QCOMPARE(m_r->selectionRange().end - m_r->selectionRange().start, 10);
    QVERIFY(!m_r->selectedText().isEmpty());
    QVERIFY(!m_r->selectionRect().isEmpty());
    const QImage withSel = m_r->renderPage();
    m_r->clearSelection();
    QVERIFY(!m_r->hasSelection());
    QVERIFY(m_r->renderPage() != withSel);       // the selection was painted
    // backwards works the same
    m_r->beginSelection(r2.left() + 1, r2.center().y());
    m_r->extendSelection(r1.left() + 1, r1.center().y());
    QCOMPARE(m_r->selectionRange().end - m_r->selectionRange().start, 10);
    // dragging far below the text stays on this page
    m_r->extendSelection(5, 5000);
    QVERIFY(m_r->hasSelection());
    QVERIFY(m_r->selectionRange().end <= last + 2);
}

void TstFeatures::selectionWordAndSentence()
{
    makeReader();
    open();
    // the paragraph "Wren walked slowly along the wall, ..." is in chapter one
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    const int off = m_r->searchResults().at(0).toMap().value(QStringLiteral("offset")).toInt();
    const QRectF r = m_r->offsetRect(off + 2);        // inside "walked"
    QVERIFY(!r.isEmpty());
    m_r->selectWordAt(r.center().x(), r.center().y());
    QCOMPARE(m_r->selectedText(), QStringLiteral("walked"));
    m_r->selectSentenceAt(r.center().x(), r.center().y());
    QVERIFY2(m_r->selectedText().startsWith(QLatin1String("Wren walked slowly along the wall,")), qPrintable(m_r->selectedText()));
    QVERIFY(m_r->selectedText().endsWith(QLatin1String("different name.")));
    m_r->clearSelection();
    m_r->selectWordAt(2, 2);            // nothing there
    QVERIFY(!m_r->hasSelection() || m_r->selectedText().size() < 30);
}

void TstFeatures::selectionCopies()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    const int off = m_r->searchResults().at(0).toMap().value(QStringLiteral("offset")).toInt();
    const QRectF r = m_r->offsetRect(off + 2);
    QVERIFY(!m_r->copySelection());     // nothing selected: nothing copied
    m_r->selectWordAt(r.center().x(), r.center().y());
    QGuiApplication::clipboard()->setText(QStringLiteral("old"));
    QVERIFY(m_r->copySelection());
    QCOMPARE(QGuiApplication::clipboard()->text(), QStringLiteral("walked"));
}

void TstFeatures::selectionClearedByPageTurn()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    const QRectF r = m_r->offsetRect(m_r->searchResults().at(0).toMap().value(QStringLiteral("offset")).toInt() + 2);
    m_r->selectWordAt(r.center().x(), r.center().y());
    QVERIFY(m_r->hasSelection());
    m_r->nextPage();
    QVERIFY(!m_r->hasSelection());
}

// ------------------------------------------------------------------ links

void TstFeatures::linksAreRecorded()
{
    auto doc = ChapterDocument::build(*m_book, 1, RenderOptions());
    QVERIFY(doc->links().size() >= 5);
    QStringList hrefs;
    for (const auto &l : doc->links()) { hrefs << l.href; QVERIFY(l.end > l.start); }
    QVERIFY(hrefs.contains(QStringLiteral("ch2.xhtml#target")));
    QVERIFY(hrefs.contains(QStringLiteral("#heading-later")));
    QVERIFY(hrefs.contains(QStringLiteral("notes.xhtml#fn1")));
    const auto &l = doc->links().first();
    QCOMPARE(doc->plainText().mid(l.start, l.end - l.start), QStringLiteral("the second chapter"));
    QCOMPARE(doc->linkAt(l.start), 0);
    QCOMPARE(doc->linkAt(l.start - 1), -1);
    QVERIFY(doc->isHeadingAt(doc->anchorOffset(QStringLiteral("heading-later"))));
    QVERIFY(!doc->isHeadingAt(doc->anchorOffset(QStringLiteral("intro"))));
    bool note = false;
    for (const auto &k : doc->links()) note = note || k.noteref;
    QVERIFY(note);
}

void TstFeatures::internalLinkJumpsAndGoesBack()
{
    makeReader();
    open();
    std::unique_ptr<ChapterDocument> keep;
    const auto l = linkTo(1, QStringLiteral("ch2.xhtml#target"), &keep);
    QVERIFY(showOffset(1, l.start));
    QVERIFY(!m_r->canGoBack());
    const int page = m_r->page();
    const QRectF r = m_r->offsetRect(l.start + 2);
    QVERIFY(m_r->tapAt(r.center().x(), r.center().y()));
    QCOMPARE(m_r->chapterSpine(), 2);
    QVERIFY(m_r->canGoBack());
    auto d2 = ChapterDocument::build(*m_book, 2, RenderOptions());
    QVERIFY(onPage(d2->anchorOffset(QStringLiteral("target"))));
    m_r->goBack();
    QCOMPARE(m_r->chapterSpine(), 1);
    QCOMPARE(m_r->page(), page);
    QVERIFY(!m_r->canGoBack());
    m_r->goBack();                      // nothing more: harmless
    QCOMPARE(m_r->chapterSpine(), 1);
    // a link with no fragment goes to the top of that file
    const auto l2 = linkTo(1, QStringLiteral("ch2.xhtml"), &keep);
    QVERIFY(showOffset(1, l2.start + 1));
    const QRectF r2 = m_r->offsetRect(l2.start + 1);
    QVERIFY(m_r->tapAt(r2.center().x(), r2.center().y()));
    QCOMPARE(m_r->chapterSpine(), 2);
    QCOMPARE(m_r->page(), 0);
}

void TstFeatures::sameFileLink()
{
    makeReader();
    open();
    std::unique_ptr<ChapterDocument> keep;
    const auto l = linkTo(1, QStringLiteral("#heading-later"), &keep);
    QVERIFY(showOffset(1, l.start));
    const int target = keep->anchorOffset(QStringLiteral("heading-later"));
    QVERIFY(!onPage(target));           // it is on another page
    const int page = m_r->page();
    const QRectF r = m_r->offsetRect(l.start + 1);
    QVERIFY(m_r->tapAt(r.center().x(), r.center().y()));
    QCOMPARE(m_r->chapterSpine(), 1);
    QVERIFY(m_r->page() > page);
    QVERIFY(onPage(target));
    m_r->goBack();
    QCOMPARE(m_r->page(), page);
}

void TstFeatures::footnoteOpensPopup()
{
    makeReader();
    open();
    std::unique_ptr<ChapterDocument> keep;
    const auto l = linkTo(1, QStringLiteral("notes.xhtml#fn1"), &keep);
    QVERIFY(showOffset(1, l.start));
    QSignalSpy note(m_r.get(), &ReaderController::footnoteRequested);
    const int page = m_r->page();
    const QRectF r = m_r->offsetRect(l.start);
    QVERIFY(m_r->tapAt(r.center().x(), r.center().y()));
    QCOMPARE(note.size(), 1);
    QVERIFY(note.first().first().toString().contains(QLatin1String("A short note")));
    QCOMPARE(m_r->chapterSpine(), 1);           // a popup, not a jump
    QCOMPARE(m_r->page(), page);
    QVERIFY(!m_r->canGoBack());
    m_r->jumpToFootnote();                      // "go to the note"
    QCOMPARE(m_r->chapterSpine(), 3);
    QVERIFY(m_r->canGoBack());
    m_r->goBack();
    QCOMPARE(m_r->chapterSpine(), 1);
    QCOMPARE(m_r->page(), page);
}

void TstFeatures::externalLinkAsksFirst()
{
    makeReader();
    open();
    QList<QUrl> opened;
    ReaderController::setUrlOpener([&](const QUrl &u) { opened << u; return true; });
    std::unique_ptr<ChapterDocument> keep;
    const auto l = linkTo(1, QStringLiteral("https://example.com"), &keep);
    QVERIFY(showOffset(1, l.start));
    QSignalSpy ask(m_r.get(), &ReaderController::externalLinkRequested);
    const QRectF r = m_r->offsetRect(l.start + 1);
    QVERIFY(m_r->tapAt(r.center().x(), r.center().y()));
    QCOMPARE(ask.size(), 1);
    QCOMPARE(ask.first().first().toString(), QStringLiteral("https://example.com/lanterns?x=1"));
    QVERIFY(opened.isEmpty());                  // nothing opens until the user confirms
    QVERIFY(m_r->openExternal(ask.first().first().toString()));
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.first().host(), QStringLiteral("example.com"));
    QVERIFY(!m_r->openExternal(QStringLiteral("file:///etc/passwd")));
    QVERIFY(!m_r->openExternal(QStringLiteral("javascript:alert(1)")));
    QVERIFY(!m_r->openExternal(QStringLiteral("mailto:a@b.c")));
    QCOMPARE(opened.size(), 1);
    ReaderController::setUrlOpener(nullptr);
}

void TstFeatures::unknownLinksDoNothing()
{
    makeReader();
    open();
    m_r->goToToc(0);
    // a tap on plain text or on the empty margin is not handled (QML turns the page)
    QVERIFY(!m_r->tapAt(1, 1));
    QVERIFY(!m_r->tapAt(-5, 20));
    QVERIFY(!m_r->tapAt(100, 100000));
}

// ------------------------------------------------------------------ bookmarks and highlights

void TstFeatures::bookmarkToggles()
{
    makeReader();
    open();
    QVERIFY(m_r->canAnnotate());
    QVERIFY(!m_r->pageBookmarked());
    m_r->goToToc(1);
    m_r->nextPage();
    QSignalSpy changed(m_r.get(), &ReaderController::annotationsChanged);
    m_r->toggleBookmark();
    QVERIFY(m_r->pageBookmarked());
    QVERIFY(changed.size() >= 1);
    QCOMPARE(m_r->bookmarks().size(), 1);
    const QVariantMap b = m_r->bookmarks().first().toMap();
    QCOMPARE(b.value(QStringLiteral("spine")).toInt(), 2);
    QVERIFY(!b.value(QStringLiteral("snippet")).toString().isEmpty());
    QVERIFY(!b.value(QStringLiteral("chapter")).toString().isEmpty());
    m_r->nextPage();
    QVERIFY(!m_r->pageBookmarked());
    m_r->goToBookmark(b.value(QStringLiteral("id")).toString());
    QVERIFY(m_r->pageBookmarked());
    QVERIFY(m_r->canGoBack());                  // jumping to a bookmark can be undone
    m_r->toggleBookmark();                      // off again
    QVERIFY(!m_r->pageBookmarked());
    QCOMPARE(m_r->bookmarks().size(), 0);
}

void TstFeatures::bookmarkSurvivesRelayoutAndRestart()
{
    const QString file = m_dir.filePath(QStringLiteral("bm.json"));
    makeReader(file);
    open();
    m_r->goToToc(1);
    for (int i = 0; i < 3; ++i) m_r->nextPage();
    m_r->toggleBookmark();
    const int off = m_r->bookmarks().first().toMap().value(QStringLiteral("off")).toInt();
    QVERIFY(m_r->pageBookmarked());
    // font size and window size change the pages, not the bookmark
    m_r->setFontSize(24);
    QVERIFY(m_r->pageBookmarked() || onPage(off));
    m_r->setViewport(420, 300, 1);
    QTRY_VERIFY(onPage(off) || m_r->pageBookmarked());
    m_r->goToToc(0);
    QVERIFY(!m_r->pageBookmarked());
    m_r->goToBookmark(m_r->bookmarks().first().toMap().value(QStringLiteral("id")).toString());
    QVERIFY(onPage(off));
    QVERIFY(m_r->pageBookmarked());
    m_r.reset();
    // another session: same file, same item
    makeReader(file);
    open();
    QCOMPARE(m_r->bookmarks().size(), 1);
    m_r->goToToc(1);
    m_r->goToBookmark(m_r->bookmarks().first().toMap().value(QStringLiteral("id")).toString());
    QVERIFY(m_r->pageBookmarked());
    QVERIFY(onPage(off));
    // a different book has none
    m_r.reset();
    makeReader(file);
    open(QStringLiteral("item-other"));
    QCOMPARE(m_r->bookmarks().size(), 0);
}

void TstFeatures::highlightSavedAndDrawn()
{
    makeReader();
    open();
    QCOMPARE(m_r->addHighlight(), QString());   // no selection: nothing
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    m_r->clearSearch();
    const QImage plain = m_r->renderPage();
    const int off = m_r->page() >= 0 ? m_r->searchResults().size() : 0;
    Q_UNUSED(off)
    // select the sentence "Wren walked slowly ..."
    int found = -1;
    for (int o = 0; o < 4000 && found < 0; ++o)
        if (!m_r->offsetRect(o).isEmpty()) { m_r->selectSentenceAt(m_r->offsetRect(o).center().x(), m_r->offsetRect(o).center().y()); if (m_r->selectedText().startsWith(QLatin1String("Wren"))) found = o; }
    QVERIFY(found >= 0);
    const QString text = m_r->selectedText();
    const QString id = m_r->addHighlight(QStringLiteral("  a note  "));
    QVERIFY(!id.isEmpty());
    QVERIFY(!m_r->hasSelection());              // the selection turned into a highlight
    QCOMPARE(m_r->highlights().size(), 1);
    const QVariantMap h = m_r->highlights().first().toMap();
    QCOMPARE(h.value(QStringLiteral("text")).toString(), text);
    QCOMPARE(h.value(QStringLiteral("note")).toString(), QStringLiteral("a note"));
    QVERIFY(m_r->renderPage() != plain);        // drawn on the page
    QVERIFY(m_r->highlightRange(id).valid());
}

void TstFeatures::highlightSurvivesRelayoutAndRestart()
{
    const QString file = m_dir.filePath(QStringLiteral("hl.json"));
    makeReader(file);
    open();
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    m_r->clearSearch();
    const int at = [&] { for (int o = 0; o < 4000; ++o) if (!m_r->offsetRect(o).isEmpty()) return o; return -1; }();
    QVERIFY(at >= 0);
    int pick = -1;
    for (int o = at; o < at + 2000 && pick < 0; ++o) {
        const QRectF r = m_r->offsetRect(o);
        if (r.isEmpty()) continue;
        m_r->selectWordAt(r.center().x(), r.center().y());
        if (m_r->selectedText() == QLatin1String("walked")) pick = o;
    }
    QVERIFY(pick >= 0);
    const QString id = m_r->addHighlight();
    const QString spineText = m_r->highlights().first().toMap().value(QStringLiteral("text")).toString();
    QCOMPARE(spineText, QStringLiteral("walked"));
    const int spine = m_r->chapterSpine();
    TextRange before = m_r->highlightRange(id);
    QVERIFY(before.valid());
    auto doc = ChapterDocument::build(*m_book, spine, RenderOptions());
    QCOMPARE(doc->plainText().mid(before.start, before.end - before.start), QStringLiteral("walked"));
    m_r->setFontSize(26);
    m_r->setViewport(500, 400, 1);
    QTRY_COMPARE(m_r->highlightRange(id).start, before.start);       // anchored by offset/CFI, not by page
    QCOMPARE(m_r->highlightRange(id).end, before.end);
    m_r.reset();
    makeReader(file);
    open();
    QCOMPARE(m_r->highlights().size(), 1);
    m_r->goToHighlight(m_r->highlights().first().toMap().value(QStringLiteral("id")).toString());
    QCOMPARE(m_r->chapterSpine(), spine);
    const TextRange after = m_r->highlightRange(id);
    QCOMPARE(after.start, before.start);
    QCOMPARE(after.end, before.end);
    QVERIFY(onPage(after.start));
}

void TstFeatures::highlightNoteAndRemove()
{
    makeReader();
    open();
    m_r->search(QStringLiteral("walked slowly"));
    waitSearch();
    m_r->goToMatch(0);
    m_r->clearSearch();
    const QImage plain = m_r->renderPage();
    const int off = [&] { for (int o = 0; o < 4000; ++o) if (!m_r->offsetRect(o).isEmpty()) return o; return -1; }();
    const QRectF r = m_r->offsetRect(off + 3);
    m_r->selectWordAt(r.center().x(), r.center().y());
    const QString id = m_r->addHighlight();
    QVERIFY(!id.isEmpty());
    QSignalSpy tapped(m_r.get(), &ReaderController::highlightActivated);
    const QRectF hr = m_r->offsetRect(m_r->highlightRange(id).start + 1);
    QVERIFY(m_r->tapAt(hr.center().x(), hr.center().y()));    // tapping a highlight opens it
    QCOMPARE(tapped.size(), 1);
    QCOMPARE(tapped.first().first().toString(), id);
    m_r->setHighlightNote(id, QStringLiteral("remember this"));
    QCOMPARE(m_r->highlights().first().toMap().value(QStringLiteral("note")).toString(), QStringLiteral("remember this"));
    m_r->removeHighlight(id);
    QCOMPARE(m_r->highlights().size(), 0);
    QCOMPARE(m_r->renderPage(), plain);
}

void TstFeatures::storeFileFormat()
{
    const QString file = m_dir.filePath(QStringLiteral("fmt.json"));
    {
        AnnotationStore s(file);
        EbookBookmark b;
        b.cfi = cfi::make(2, QStringLiteral("/4/10/1:5"));
        b.spine = 2;
        b.off = 40;
        b.chapter = QStringLiteral("Two");
        b.snippet = QStringLiteral("hello");
        s.addBookmark(QStringLiteral("lib-item-1"), b);
        EbookHighlight h;
        h.cfi = cfi::make(1, QStringLiteral("/4/2/1:0"));
        h.endCfi = cfi::make(1, QStringLiteral("/4/2/1:9"));
        h.text = QStringLiteral("some text");
        h.note = QStringLiteral("n");
        s.addHighlight(QStringLiteral("lib-item-1"), h);
    }
    AnnotationStore t(file);
    QCOMPARE(t.bookmarks(QStringLiteral("lib-item-1")).size(), 1);
    QCOMPARE(t.highlights(QStringLiteral("lib-item-1")).first().note, QStringLiteral("n"));
    QVERIFY(cfi::parse(t.bookmarks(QStringLiteral("lib-item-1")).first().cfi).valid());
    QCOMPARE(t.bookmarks(QStringLiteral("other")).size(), 0);
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QByteArray raw = f.readAll();
    QVERIFY(raw.contains("\"version\":1"));
    QVERIFY(raw.contains("epubcfi(/6/6!/4/10/1:5)"));
    QFile bad(m_dir.filePath(QStringLiteral("bad.json")));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("{not json");
    bad.close();
    AnnotationStore u(bad.fileName());          // a damaged file is ignored, not fatal
    QCOMPARE(u.bookmarks(QStringLiteral("x")).size(), 0);
}

QTEST_MAIN(TstFeatures)
#include "tst_features.moc"
