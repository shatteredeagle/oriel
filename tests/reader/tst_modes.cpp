// SPDX-License-Identifier: MIT
// Reader layout modes (paged, two-page spread, continuous scroll), chapter and book moves, and the page-turn setting.
// The text is links.epub; the viewport is small so that every chapter has many pages and scrolls.
#include "reader_controller.h"
#include <QFile>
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

class TstModes : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    QString m_ini, m_annots;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;

    void makeReader(bool keepFiles = false)
    {
        if (!keepFiles) {
            const quint32 n = QRandomGenerator::global()->generate();
            m_ini = m_dir.filePath(QStringLiteral("s%1.ini").arg(n));
            m_annots = m_dir.filePath(QStringLiteral("a%1.json").arg(n));
        }
        m_r.reset();
        m_settings = std::make_unique<QSettings>(m_ini, QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        o.annotationsPath = m_annots;
        m_r = std::make_unique<ReaderController>(o);
    }
    // a reader in this mode and size, with links.epub open (an ebook item: the position is its own)
    void open(const QString &mode, double w, double h, const QString &startCfi = {}, bool enabled = true)
    {
        makeReader();
        m_r->setModesEnabled(enabled);
        m_r->setLayoutMode(mode);
        m_r->setViewport(w, h, 1);
        m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
        m_r->onEbookData(QStringLiteral("item-1"), fixture("links.epub"), startCfi);
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
    // the pixels of the right half of the page image hold text (anything but the page colour)
    static bool hasInk(const QImage &img, const QRect &r, const QColor &bg)
    {
        for (int y = r.top(); y < r.bottom(); ++y)
            for (int x = r.left(); x < r.right(); ++x)
                if (QColor(img.pixel(x, y)) != bg) return true;
        return false;
    }
private slots:
    void layoutIsPagedUnlessEnabled();
    void settingsPersist();
    void spreadFallsBackWhenNarrow();
    void spreadPairingIsStable();
    void spreadSelectionAndRects();
    void spreadRendersBothPages();
    void scrollMovesByPixelsAndKeepsPages();
    void scrollPositionSurvivesRelayoutAndRestart();
    void scrollSearchBookmarksSelectionHighlights();
    void scrollSpeechFollowsOnlyWhenOutOfView();
    void scrollNextPageIsAScreenfulThenNextChapter();
    void chapterAndBookMoves();
    void spreadOddChapterEndsWithAQuietMark();
    void startChaptersOnRightKeepsPairing();
    void scrollSelectionAutoScrollsAtTheEdge();
    void scrollSelectionBarStaysUsableOffScreen();
    void modeSwitchKeepsThePlace();
    void pagedBehaviourUnchanged();
};

void TstModes::layoutIsPagedUnlessEnabled()
{
    open(QStringLiteral("scroll"), 900, 160, {}, false);       // a host that did not ask for modes (the phone) gets pages
    QCOMPARE(m_r->layoutMode(), QStringLiteral("scroll"));      // the setting is kept ...
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("paged"));    // ... but not shown
    QCOMPARE(m_r->pagesShown(), 1);
    QVERIFY(!m_r->scrollBy(100));
    m_r->setModesEnabled(true);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("scroll"));
    m_r->setLayoutMode(QStringLiteral("nonsense"));
    QCOMPARE(m_r->layoutMode(), QStringLiteral("paged"));
}

void TstModes::settingsPersist()
{
    makeReader();
    QCOMPARE(m_r->layoutMode(), QStringLiteral("paged"));               // defaults: today's behaviour
    QCOMPARE(m_r->pageTurnAnimation(), QStringLiteral("none"));
    m_r->setLayoutMode(QStringLiteral("spread"));
    m_r->setPageTurnAnimation(QStringLiteral("slide"));
    m_r->setPageTurnAnimation(QStringLiteral("wobble"));                // unknown: falls back to none
    QCOMPARE(m_r->pageTurnAnimation(), QStringLiteral("none"));
    m_r->setPageTurnAnimation(QStringLiteral("fade"));
    makeReader(true);                                                   // a new session, same settings file
    QCOMPARE(m_r->layoutMode(), QStringLiteral("spread"));
    QCOMPARE(m_r->pageTurnAnimation(), QStringLiteral("fade"));
}

void TstModes::spreadFallsBackWhenNarrow()
{
    open(QStringLiteral("spread"), 500, 160);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("paged"));
    QSignalSpy lay(m_r.get(), &ReaderController::layoutChanged);
    m_r->setViewport(1000, 160, 1);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("spread"));
    QVERIFY(lay.size() >= 1);
    QCOMPARE(m_r->pagesShown(), 2);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 2, 2000);
    m_r->setViewport(700, 160, 1);                                      // narrow again
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("paged"));
    QCOMPARE(m_r->pagesShown(), 1);
    QVERIFY(ReaderController::spreadMinWidth() > 600);
}

void TstModes::spreadPairingIsStable()
{
    open(QStringLiteral("spread"), 1000, 160);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 4, 2000);
    QCOMPARE(m_r->page() % 2, 0);
    const int n = m_r->pageCount();
    // forward through the chapter: always the pairs (0,1), (2,3), ...
    int prev = m_r->page(), steps = 0;
    while (steps < 100) {
        const int sp = m_r->chapterSpine();
        m_r->nextPage();
        if (m_r->chapterSpine() != sp) break;
        QCOMPARE(m_r->page() % 2, 0);
        QCOMPARE(m_r->page(), prev + 2);
        prev = m_r->page();
        ++steps;
    }
    QVERIFY2(steps >= (n - 1) / 2 - 1, qPrintable(QString::number(steps)));
    // back from the start of a chapter: the last pair of the previous one
    m_r->prevPage();
    QCOMPARE(m_r->page() % 2, 0);
    QVERIFY(m_r->page() >= m_r->pageCount() - 2);
    const int sp = m_r->chapterSpine();
    m_r->prevPage();
    QCOMPARE(m_r->chapterSpine(), sp);
    QCOMPARE(m_r->page() % 2, 0);
    // a place anywhere (an odd page) shows on its pair
    m_r->chapterStart();
    QCOMPARE(m_r->page(), 0);
    m_r->goToToc(1);
    QCOMPARE(m_r->page() % 2, 0);
}

void TstModes::spreadSelectionAndRects()
{
    open(QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 3, 2000);
    const double colW = (1000 - ReaderController::kSpreadGap) / 2;
    // the text of the left page is on the left, the right page's on the right
    const int rightStart = m_r->viewStart();
    QVERIFY(m_r->viewEnd() > rightStart);
    QVERIFY(!m_r->offsetRect(m_r->viewStart()).isEmpty());
    QVERIFY(m_r->offsetRect(m_r->viewStart()).x() < colW);
    QVERIFY(!m_r->offsetRect(m_r->viewEnd() - 2).isEmpty());
    // a drag across the right column selects text that lies on the right page
    const int mid = m_r->viewEnd();
    m_r->beginSelection(colW + ReaderController::kSpreadGap + 5, 5);
    m_r->extendSelection(colW + ReaderController::kSpreadGap + 200, 40);
    QVERIFY(m_r->hasSelection());
    QVERIFY(m_r->selectionRange().start > m_r->viewStart() && m_r->selectionRange().end <= mid);
    QVERIFY(!m_r->selectedText().isEmpty());
    QVERIFY(!m_r->selectionRect().isEmpty());
    QVERIFY(m_r->selectionRect().x() >= colW);
    m_r->clearSelection();
    // a click in the gap hits nothing
    m_r->beginSelection(colW + 10, 10);
    QVERIFY(!m_r->hasSelection());
    // double click a word on the left page
    m_r->selectWordAt(30, 8);
    QVERIFY(m_r->hasSelection());
    QVERIFY(m_r->selectionRect().right() <= colW + 1);
}

void TstModes::spreadRendersBothPages()
{
    open(QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 3, 2000);
    const QImage img = m_r->renderPage();
    QCOMPARE(img.width(), 1000);
    const QColor bg = m_r->pageColor();
    QVERIFY(hasInk(img, QRect(0, 0, 450, 200), bg));
    QVERIFY(hasInk(img, QRect(550, 0, 440, 200), bg));
    QVERIFY(!hasInk(img, QRect(480, 0, 40, 200), bg));              // the gutter stays empty
}

void TstModes::scrollMovesByPixelsAndKeepsPages()
{
    open(QStringLiteral("scroll"), 300, 120);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("scroll"));
    QVERIFY(m_r->scrollSize() < 1);
    QCOMPARE(m_r->scrollPosition(), 0.0);
    QCOMPARE(m_r->viewStart(), 0);
    QVERIFY(m_r->atChapterStart());
    QVERIFY(!m_r->atChapterEnd());
    QVERIFY(!m_r->scrollBy(-50));                                   // at the top: nothing to do
    QSignalSpy sc(m_r.get(), &ReaderController::scrollChanged);
    QSignalSpy rev(m_r.get(), &ReaderController::revisionChanged);
    QVERIFY(m_r->scrollBy(37));
    QVERIFY(sc.size() >= 1 && rev.size() >= 1);                    // the image is re-requested
    QVERIFY(m_r->scrollPosition() > 0);
    const int s1 = m_r->viewStart();
    m_r->scrollBy(300);
    QVERIFY(m_r->viewStart() > s1);
    QVERIFY(m_r->viewEnd() > m_r->viewStart());
    QVERIFY(m_r->page() > 0);                                       // the page number follows the top of the window
    m_r->scrollLines(-2);
    QVERIFY(m_r->viewStart() <= m_r->viewStart() + 1);
    // the drawn image is the window, not a page band: text reaches the very top row after a pixel scroll
    QVERIFY(hasInk(m_r->renderPage(), QRect(0, 0, 300, 40), m_r->pageColor()));
    // fraction (the scroll bar) round trip
    m_r->scrollToFraction(0.5);
    QVERIFY(qAbs(m_r->scrollPosition() - 0.5) < 0.01);
    m_r->scrollToFraction(1.0);
    QVERIFY(m_r->atChapterEnd());
    QVERIFY(!m_r->scrollBy(10));                                    // never crosses into the next chapter by itself
    QCOMPARE(m_r->chapterSpine(), 1);
    m_r->scrollToFraction(0.0);
    QVERIFY(m_r->atChapterStart());
}

void TstModes::scrollPositionSurvivesRelayoutAndRestart()
{
    open(QStringLiteral("scroll"), 300, 120);
    m_r->scrollBy(600);
    const int before = m_r->viewStart();
    QVERIFY(before > 0);
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->closeReader();                                             // flushes the position
    QVERIFY(saved.size() >= 1);
    const QString cfi = saved.last().at(1).toString();
    QVERIFY(!cfi.isEmpty());
    // a resize keeps the first visible character (within a line or two)
    m_r->openReader();
    m_r->setViewport(260, 120, 1);
    QTRY_VERIFY_WITH_TIMEOUT(qAbs(m_r->viewStart() - before) < 120, 2000);
    // a new session opens at the saved place in the same mode
    makeReader(true);
    m_r->setModesEnabled(true);
    m_r->setViewport(300, 120, 1);
    m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-1"), fixture("links.epub"), cfi);
    m_r->openReader();
    QCOMPARE(m_r->layoutMode(), QStringLiteral("scroll"));          // the mode itself persisted
    QVERIFY(qAbs(m_r->viewStart() - before) < 120);
    // and the same place opens in paged mode on the page that holds it
    m_r->setLayoutMode(QStringLiteral("paged"));
    QTRY_COMPARE_WITH_TIMEOUT(m_r->effectiveMode(), QStringLiteral("paged"), 2000);
    QVERIFY(m_r->viewStart() <= before + 5);
    QVERIFY(m_r->viewEnd() > m_r->viewStart());
}

void TstModes::scrollSearchBookmarksSelectionHighlights()
{
    open(QStringLiteral("scroll"), 300, 120);
    // search: a match far down is brought into view, and painted there
    m_r->search(QStringLiteral("lantern"));
    QTRY_VERIFY_WITH_TIMEOUT(!m_r->searchRunning() && m_r->searchCount() > 3, 8000);
    m_r->goToMatch(2);
    const QVariantMap hit = m_r->searchResults().at(2).toMap();
    QCOMPARE(m_r->chapterSpine(), hit.value(QStringLiteral("spine")).toInt());
    const int off = hit.value(QStringLiteral("offset")).toInt();
    QVERIFY2(!m_r->offsetRect(off).isEmpty(), "the match is inside the window");
    QVERIFY(m_r->offsetRect(off).y() >= 0 && m_r->offsetRect(off).y() < 120);
    m_r->clearSearch();
    // selection by word at a point in the window, then highlight; the highlight is stored with a CFI and drawn
    m_r->scrollToFraction(0.0);
    m_r->scrollBy(150);
    const QImage plain = m_r->renderPage();
    m_r->selectWordAt(20, 30);
    QVERIFY(m_r->hasSelection());
    const QString word = m_r->selectedText();
    QVERIFY(!word.isEmpty());
    QVERIFY(!m_r->selectionRect().isEmpty());
    QVERIFY(m_r->renderPage() != plain);                            // the selection is painted
    QVERIFY(m_r->copySelection());
    const QString id = m_r->addHighlight(QStringLiteral("n"));
    QVERIFY(!id.isEmpty());
    QCOMPARE(m_r->highlights().size(), 1);
    m_r->clearSelection();
    QVERIFY(m_r->renderPage() != plain);                            // the highlight stays painted
    const TextRange hr = m_r->highlightRange(id);
    QVERIFY(hr.valid());
    // a click on the highlight is reported, a click elsewhere is not
    QSignalSpy act(m_r.get(), &ReaderController::highlightActivated);
    const QRectF hrect = m_r->offsetRect(hr.start);
    QVERIFY(m_r->tapAt(hrect.center().x(), hrect.center().y()));
    QCOMPARE(act.size(), 1);
    // scrolled away the selection bar has nothing to show; the highlight is still listed
    m_r->scrollToFraction(0.5);
    m_r->beginSelection(5, 10);
    m_r->extendSelection(250, 100);
    QVERIFY(m_r->hasSelection());
    m_r->scrollToFraction(0.0);
    m_r->scrollBy(1);
    QVERIFY(m_r->selectionRect().isEmpty() || m_r->selectionRect().y() >= -200);
    m_r->clearSelection();
    QCOMPARE(m_r->highlights().size(), 1);
    // bookmarks: the one on the window marks it; scrolling away unmarks; the list entry jumps back
    m_r->scrollToFraction(0.0);
    QVERIFY(!m_r->pageBookmarked());
    m_r->toggleBookmark();
    QVERIFY(m_r->pageBookmarked());
    QCOMPARE(m_r->bookmarks().size(), 1);
    const QString bid = m_r->bookmarks().at(0).toMap().value(QStringLiteral("id")).toString();
    m_r->scrollToFraction(1.0);
    QVERIFY(!m_r->pageBookmarked());
    m_r->goToBookmark(bid);
    QVERIFY(m_r->pageBookmarked());
    m_r->toggleBookmark();
    QVERIFY(!m_r->pageBookmarked());
    QCOMPARE(m_r->bookmarks().size(), 0);
}

void TstModes::scrollSpeechFollowsOnlyWhenOutOfView()
{
    open(QStringLiteral("scroll"), 300, 120);
    const int first = m_r->viewStart();
    const int inView = m_r->viewStart() + 12;
    m_r->speakAt({inView, inView + 2});                             // already visible: the text stays put
    QCOMPARE(m_r->viewStart(), first);
    QCOMPARE(m_r->scrollPosition(), 0.0);
    // far below: scrolls, and the sentence is then visible
    const int far = m_r->chapterText().size() - 10;
    m_r->speakAt({far, far + 5});
    QVERIFY(m_r->scrollPosition() > 0.5);
    QVERIFY(!m_r->offsetRect(far).isEmpty());
    // speech and follow are not "the user moved": nothing was counted as navigation... but a wheel is
    QSignalSpy nav(m_r.get(), &ReaderController::userNavigated);
    m_r->scrollBy(-40);
    QCOMPARE(nav.size(), 1);
}

void TstModes::scrollNextPageIsAScreenfulThenNextChapter()
{
    open(QStringLiteral("scroll"), 300, 120);
    const int sp = m_r->chapterSpine();
    int guard = 0;
    qreal last = -1;
    while (m_r->chapterSpine() == sp && guard++ < 400) {
        QVERIFY(m_r->scrollPosition() >= last);
        last = m_r->scrollPosition();
        m_r->nextPage();
    }
    QVERIFY(m_r->chapterSpine() != sp);                              // past the end: the next chapter, at its top
    QVERIFY(m_r->atChapterStart());
    QCOMPARE(m_r->viewStart(), 0);
    m_r->prevPage();                                                 // back: the previous chapter, at its end
    QCOMPARE(m_r->chapterSpine(), sp);
    QVERIFY(m_r->atChapterEnd());
    m_r->prevPage();
    QVERIFY(!m_r->atChapterEnd());
    QVERIFY(m_r->scrollPosition() > 0.5);
}

void TstModes::chapterAndBookMoves()
{
    for (const QString mode : {QStringLiteral("paged"), QStringLiteral("scroll"), QStringLiteral("spread")}) {
        open(mode, mode == QLatin1String("spread") ? 1000 : 300, 120);
        const int firstSpine = m_r->chapterSpine();
        m_r->nextPage(); m_r->nextPage(); m_r->nextPage();
        QVERIFY2(!m_r->atChapterStart(), qPrintable(mode));
        m_r->chapterEnd();
        QVERIFY2(m_r->atChapterEnd(), qPrintable(mode));
        QCOMPARE(m_r->chapterSpine(), firstSpine);
        m_r->chapterStart();
        QVERIFY2(m_r->atChapterStart(), qPrintable(mode));
        QCOMPARE(m_r->viewStart(), 0);
        m_r->nextChapter();
        QVERIFY2(m_r->chapterSpine() > firstSpine, qPrintable(mode));
        const int second = m_r->chapterSpine();
        m_r->nextPage();
        m_r->prevChapter();                                          // first the top of this chapter ...
        QCOMPARE(m_r->chapterSpine(), second);
        QVERIFY(m_r->atChapterStart());
        m_r->prevChapter();                                          // ... then the one before
        QCOMPARE(m_r->chapterSpine(), firstSpine);
        m_r->bookEnd();
        QVERIFY2(m_r->chapterSpine() > second, qPrintable(mode));
        QVERIFY2(m_r->atChapterEnd(), qPrintable(mode));
        const int lastSpine = m_r->chapterSpine();
        m_r->nextChapter();                                          // nothing after the last one
        QCOMPARE(m_r->chapterSpine(), lastSpine);
        m_r->bookStart();
        QCOMPARE(m_r->chapterSpine(), firstSpine);
        QVERIFY2(m_r->atChapterStart(), qPrintable(mode));
        m_r->prevChapter();                                          // nothing before the first
        QCOMPARE(m_r->chapterSpine(), firstSpine);
        m_r->closeReader();
    }
}

void TstModes::modeSwitchKeepsThePlace()
{
    open(QStringLiteral("paged"), 1000, 120);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 6, 2000);
    m_r->nextPage(); m_r->nextPage(); m_r->nextPage();
    const int here = m_r->viewStart();
    m_r->setLayoutMode(QStringLiteral("scroll"));
    QTRY_COMPARE_WITH_TIMEOUT(m_r->effectiveMode(), QStringLiteral("scroll"), 2000);
    QVERIFY(qAbs(m_r->viewStart() - here) < 150);
    const int inScroll = m_r->viewStart();
    m_r->setLayoutMode(QStringLiteral("spread"));
    QTRY_COMPARE_WITH_TIMEOUT(m_r->effectiveMode(), QStringLiteral("spread"), 2000);
    QCOMPARE(m_r->page() % 2, 0);
    QVERIFY(m_r->viewStart() <= inScroll + 5 && m_r->viewEnd() > inScroll);
}

void TstModes::pagedBehaviourUnchanged()
{
    open(QStringLiteral("paged"), 300, 120);
    QCOMPARE(m_r->effectiveMode(), QStringLiteral("paged"));
    QCOMPARE(m_r->pageStartOffset(), 0);
    const int n = m_r->pageCount();
    QVERIFY(n > 3);
    m_r->nextPage();
    QCOMPARE(m_r->page(), 1);
    m_r->prevPage();
    QCOMPARE(m_r->page(), 0);
    QVERIFY(!m_r->scrollBy(10));
    QCOMPARE(m_r->scrollSize(), 1.0);
    const QImage img = m_r->renderPage();
    QCOMPARE(img.width(), 300);
    QVERIFY(hasInk(img, QRect(0, 0, 300, 120), m_r->pageColor()));
}

void TstModes::spreadOddChapterEndsWithAQuietMark()
{
    open(QStringLiteral("spread"), 1000, 200);
    const QColor bg = m_r->pageColor();
    bool found = false;
    // find a height at which some chapter has an odd number of pages
    for (int h = 150; h <= 290 && !found; h += 9) {
        m_r->setViewport(1000, h, 1);
        QTest::qWait(150);
        m_r->bookStart();
        for (int guard = 0; guard < 12 && !found; ++guard) {
            if (m_r->pageCount() >= 3 && m_r->pageCount() % 2 == 1) { found = true; break; }
            const int sp = m_r->chapterSpine();
            m_r->nextChapter();
            if (m_r->chapterSpine() == sp) break;
        }
    }
    QVERIFY2(found, "a chapter with an odd page count");
    m_r->chapterEnd();
    QCOMPARE(m_r->page(), m_r->pageCount() - 1);              // the last pair is (n-1, nothing)
    QCOMPARE(m_r->page() % 2, 0);
    const QImage img = m_r->renderPage();
    const int h = img.height();
    QVERIFY(hasInk(img, QRect(0, 0, 450, h), bg));            // the last page is on the left
    QVERIFY2(hasInk(img, QRect(550, 0, 440, h), bg), "a small mark on the empty page");
    // ... and only a small one, in the middle of the page
    QVERIFY(!hasInk(img, QRect(550, 0, 440, h / 2 - 10), bg));
    QVERIFY(!hasInk(img, QRect(550, h / 2 + 10, 440, h / 2 - 10), bg));
    QVERIFY(!hasInk(img, QRect(550, 0, 150, h), bg));
    // nothing to select on it
    m_r->beginSelection(800, h / 2);
    QVERIFY(!m_r->hasSelection());
}

void TstModes::startChaptersOnRightKeepsPairing()
{
    open(QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 5, 2000);
    const QColor bg = m_r->pageColor();
    QVERIFY(!m_r->startChaptersOnRight());
    QVERIFY(hasInk(m_r->renderPage(), QRect(0, 0, 450, 200), bg));          // default: the chapter opens on the left
    m_r->setStartChaptersOnRight(true);
    QVERIFY(m_r->startChaptersOnRight());
    m_r->chapterStart();
    QCOMPARE(m_r->page(), 0);
    QCOMPARE(m_r->viewStart(), 0);
    const QImage img = m_r->renderPage();
    QVERIFY2(!hasInk(img, QRect(0, 0, 450, 200), bg), "the left page is blank");
    QVERIFY(hasInk(img, QRect(550, 0, 440, 200), bg));
    m_r->beginSelection(30, 8);                                             // nothing on the blank page
    QVERIFY(!m_r->hasSelection());
    // the pairs are now (-,0) (1,2) (3,4) ...: pages move by two from the odd ones
    m_r->nextPage();
    QCOMPARE(m_r->page(), 1);
    QVERIFY(hasInk(m_r->renderPage(), QRect(0, 0, 450, 200), bg));
    m_r->nextPage();
    QCOMPARE(m_r->page(), 3);
    m_r->prevPage(); QCOMPARE(m_r->page(), 1);
    m_r->prevPage(); QCOMPARE(m_r->page(), 0);                              // back to the first pair (blank, 0)
    QVERIFY(m_r->atChapterStart());
    // another chapter opens on its right page too
    m_r->nextChapter();
    QVERIFY(!hasInk(m_r->renderPage(), QRect(0, 0, 450, 200), bg));
    // moving back from a chapter start lands on the last pair of the one before
    m_r->prevPage();
    QVERIFY(m_r->page() >= m_r->pageCount() - 2);
    // the choice is kept between sessions, and turning it off restores the (0,1) pairs
    makeReader(true);
    QVERIFY(m_r->startChaptersOnRight());
    m_r->setStartChaptersOnRight(false);
    makeReader(true);
    QVERIFY(!m_r->startChaptersOnRight());
    open(QStringLiteral("spread"), 1000, 200);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->pageCount() > 5, 2000);
    m_r->setStartChaptersOnRight(true);
    m_r->nextPage();
    m_r->setStartChaptersOnRight(false);
    QCOMPARE(m_r->page() % 2, 0);
}

void TstModes::scrollSelectionAutoScrollsAtTheEdge()
{
    open(QStringLiteral("scroll"), 300, 120);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->scrollSize() < 0.5, 2000);
    m_r->scrollToFraction(0.1);
    m_r->beginSelection(10, 10);
    m_r->extendSelection(250, 100);
    QVERIFY(m_r->hasSelection());
    const int len0 = m_r->selectedText().size();
    const double pos0 = m_r->scrollPosition();
    // the pointer waits below the window: every tick scrolls and the selection grows
    int moved = 0;
    for (int i = 0; i < 12; ++i)
        if (m_r->autoScrollSelection(250, 140)) ++moved;
    QVERIFY2(moved >= 8, qPrintable(QString::number(moved)));
    QVERIFY(m_r->scrollPosition() > pos0);
    QVERIFY2(m_r->selectedText().size() > len0 + 100, qPrintable(QString::number(m_r->selectedText().size())));
    // further out is faster
    const double a = m_r->scrollPosition();
    m_r->autoScrollSelection(250, 121);
    const double slow = m_r->scrollPosition() - a;
    const double b = m_r->scrollPosition();
    m_r->autoScrollSelection(250, 240);
    const double fast = m_r->scrollPosition() - b;
    QVERIFY(fast > slow);
    // above the window: scrolls back up
    const double c = m_r->scrollPosition();
    QVERIFY(m_r->autoScrollSelection(250, -30));
    QVERIFY(m_r->scrollPosition() < c);
    // the middle of the window does nothing
    const double d = m_r->scrollPosition();
    QVERIFY(!m_r->autoScrollSelection(150, 60));
    QCOMPARE(m_r->scrollPosition(), d);
    // at the end of the chapter it stops without trouble and keeps the selection
    m_r->scrollToFraction(1.0);
    QVERIFY(!m_r->autoScrollSelection(250, 140));
    QVERIFY(m_r->hasSelection());
    // no selection, or paged mode: nothing happens
    m_r->clearSelection();
    QVERIFY(!m_r->autoScrollSelection(250, 140));
    open(QStringLiteral("paged"), 300, 120);
    m_r->beginSelection(10, 10);
    m_r->extendSelection(100, 60);
    QVERIFY(!m_r->autoScrollSelection(100, 140));
}

void TstModes::scrollSelectionBarStaysUsableOffScreen()
{
    open(QStringLiteral("scroll"), 300, 120);
    QTRY_VERIFY_WITH_TIMEOUT(m_r->scrollSize() < 0.5, 2000);
    m_r->scrollToFraction(0.3);
    m_r->selectWordAt(20, 30);
    QVERIFY(m_r->hasSelection());
    QVERIFY(!m_r->selectionRect().isEmpty());
    // scrolled far down: the selection is above the window; the bar gets a spot on the top edge instead of vanishing
    m_r->scrollBy(600);
    QVERIFY(m_r->hasSelection());
    QRectF r = m_r->selectionRect();
    QVERIFY(!r.isEmpty() && r.height() > 0);
    QCOMPARE(r.top(), 0.0);
    QVERIFY(r.center().x() > 0 && r.center().x() < 300);
    // scrolled far up: below the window, on the bottom edge
    m_r->scrollToFraction(0.0);
    r = m_r->selectionRect();
    QVERIFY(!r.isEmpty() && r.height() > 0);
    QVERIFY(r.top() >= 100 && r.bottom() <= 121);
    // partly visible: a rect inside the window
    m_r->scrollToFraction(0.3);
    m_r->beginSelection(10, 100);
    m_r->extendSelection(250, 118);
    m_r->scrollBy(60);
    r = m_r->selectionRect();
    QVERIFY(!r.isEmpty());
    QVERIFY(r.top() >= -1 && r.bottom() <= 125);
}

QTEST_MAIN(TstModes)
#include "tst_modes.moc"
