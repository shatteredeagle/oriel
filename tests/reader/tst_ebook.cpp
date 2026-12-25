// SPDX-License-Identifier: MIT
// Ebook items (no audio): CFI strings, position <-> path round trips, and the controller's standalone mode.
#include "cfi.h"
#include "chapter_document.h"
#include "epub_maker.h"
#include "epub_book.h"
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

class TstEbook : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;

    void makeReader()
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        m_r = std::make_unique<ReaderController>(o);
        m_r->setViewport(260, 120, 1);
    }
    void openItem(const QString &startCfi = {})
    {
        QSignalSpy asked(m_r.get(), &ReaderController::ebookRequested);
        m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
        QCOMPARE(asked.size(), 1);
        m_r->onEbookData(QStringLiteral("item-1"), fixture("tiny.epub"), startCfi);
        m_r->openReader();
        QVERIFY(m_r->isOpen());
    }
private slots:
    void asyncOpenParsesOffTheGuiThread();
    void asyncOpenDropsAStaleBook();
    void parsesPlainCfi();
    void parsesWhatOtherAppsWrite();
    void rejectsGarbage();
    void makeRoundTrips();
    void pathAtInvertsDocOffset();
    void nearFindsTextUnderAnElement();
    void opensWithoutAudioOrServer();
    void savesPositionOnClose();
    void restoresSavedPosition();
    void autosavesAfterAPause();
    void savesWhenTheAppLeavesTheForeground();
    void finishedAtTheLastPage();
    void jumpingToTheEndIsNotFinished();
    void finishedIsReportedOncePerArrival();
    void playerBookChangeDoesNotCloseTheBook();
    void audioPlayerEmptyingDoesNotCloseTheBook();
    void plainReadWhileAudioPlaysDoesNotFollow();
    void closingPlainReadRestoresReadAlong();
    void nonEpubIsExplained();
    void failureIsShown();
    void failedOpenOffersRetry();
    void retryReopensTheSameBook();
    void emptyItemIdIsAnError();
    void unsupportedFormatHasNoRetry();
    void unreadCoverPositionOpensAtTheStart();
    void openingWithoutPagingSavesNothing();
    void startOfStoryAction();
    void startSpineFromGuide();
    void startSpineFromLandmarks();
    void opensAtTheBeginningNotTheCover();
    void savedPlaceBeatsTheBeginning();
};

void TstEbook::parsesPlainCfi()
{
    const auto c = cfi::parse(QStringLiteral("epubcfi(/6/14!/4/2/4/1:17)"));
    QVERIFY(c.valid());
    QCOMPARE(c.spineIndex, 6);
    QCOMPARE(c.path, QStringLiteral("/4/2/4/1:17"));
    QCOMPARE(cfi::parse(QStringLiteral("epubcfi(/6/2!)")).spineIndex, 0);
    QVERIFY(cfi::parse(QStringLiteral("epubcfi(/6/2!)")).path.isEmpty());
}

void TstEbook::parsesWhatOtherAppsWrite()
{
    // epub.js adds id assertions; ranges name parent,start,end
    auto c = cfi::parse(QStringLiteral("epubcfi(/6/8[chap03]!/4[body01]/10[para05]/3:10)"));
    QVERIFY(c.valid());
    QCOMPARE(c.spineIndex, 3);
    QCOMPARE(c.path, QStringLiteral("/4/10/3:10"));
    c = cfi::parse(QStringLiteral("epubcfi(/6/4!/4/2,/1:0,/1:5)"));
    QVERIFY(c.valid());
    QCOMPARE(c.spineIndex, 1);
    QCOMPARE(c.path, QStringLiteral("/4/2/1:0"));
    c = cfi::parse(QStringLiteral("epubcfi(/6/4!/4/2/1:3~12.5@10:20)"));   // temporal / spatial offsets are dropped
    QCOMPARE(c.path, QStringLiteral("/4/2/1:3"));
}

void TstEbook::rejectsGarbage()
{
    QVERIFY(!cfi::parse({}).valid());
    QVERIFY(!cfi::parse(QStringLiteral("page 12")).valid());
    QVERIFY(!cfi::parse(QStringLiteral("epubcfi(/4/2!/4)")).valid());     // not the spine step
    QVERIFY(!cfi::parse(QStringLiteral("epubcfi(/6/3!/4)")).valid());     // odd step: not an itemref
    QVERIFY(!cfi::parse(QStringLiteral("epubcfi(/6/0!/4)")).valid());
}

void TstEbook::makeRoundTrips()
{
    for (int spine : {0, 1, 5, 40}) {
        const QString s = cfi::make(spine, QStringLiteral("/4/2/4/1:17"));
        const auto c = cfi::parse(s);
        QVERIFY2(c.valid(), qPrintable(s));
        QCOMPARE(c.spineIndex, spine);
        QCOMPARE(c.path, QStringLiteral("/4/2/4/1:17"));
    }
    QCOMPARE(cfi::make(6, QStringLiteral("/4/2")), QStringLiteral("epubcfi(/6/14!/4/2)"));
}

void TstEbook::pathAtInvertsDocOffset()
{
    auto book = EpubBook::open(fixture("tiny.epub"));
    QVERIFY(book);
    const int spine = 0;
    auto doc = ChapterDocument::build(*book, spine, RenderOptions());
    QVERIFY(!doc->plainText().isEmpty());
    int checked = 0;
    for (int pos = 0; pos < doc->plainText().size(); pos += 1) {
        const QString path = doc->pathAt(pos);
        if (path.isEmpty()) continue;
        const int back = doc->docOffset(path);
        QVERIFY2(back >= 0, qPrintable(path));
        QVERIFY2(back <= pos, qPrintable(QStringLiteral("%1 -> %2 -> %3").arg(pos).arg(path).arg(back)));
        QVERIFY2(pos - back < 4, qPrintable(QStringLiteral("%1 -> %2 -> %3").arg(pos).arg(path).arg(back)));   // at most collapsed whitespace away
        ++checked;
    }
    QVERIFY(checked > 5);
}

void TstEbook::nearFindsTextUnderAnElement()
{
    auto book = EpubBook::open(fixture("tiny.epub"));
    auto doc = ChapterDocument::build(*book, 0, RenderOptions());
    const QString p = doc->pathAt(doc->plainText().size() / 2);
    QVERIFY(!p.isEmpty());
    // an element path (what other apps often save): drop the text step and the offset
    QVector<int> steps;
    int off;
    QVERIFY(ChapterDocument::parseCfi(p, &steps, &off));
    steps.removeLast();
    QString elem;
    for (int s : steps) elem += QLatin1Char('/') + QString::number(s);
    QVERIFY(doc->docOffset(elem) < 0);          // exact lookup does not know elements
    QVERIFY(doc->docOffsetNear(elem) >= 0);     // the loose one lands on the text inside
    QCOMPARE(doc->docOffsetNear(QStringLiteral("/99/99/99")), doc->docOffsetNear(QStringLiteral("/99/99")));   // unknown: -1 both
}

void TstEbook::opensWithoutAudioOrServer()
{
    makeReader();
    QVERIFY(!m_r->configured());                 // no BookBridge at all
    openItem();
    QVERIFY(m_r->ebookOnly());
    QVERIFY(!m_r->following());
    QVERIFY(!m_r->canPlayFromHere());
    QVERIFY(!m_r->available());                  // the Read Along button stays hidden
    QVERIFY(m_r->pageCount() >= 1);
    QCOMPARE(m_r->page(), 0);
    QVERIFY(m_r->readProgress() < 0.05);
    QVERIFY(!m_r->renderPage().isNull());
}

void TstEbook::savesPositionOnClose()
{
    makeReader();
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    int turned = 0;
    for (int i = 0; i < 6; ++i) { m_r->nextPage(); ++turned; }
    const double progress = m_r->readProgress();
    QVERIFY(progress > 0);
    m_r->closeReader();
    QVERIFY(saved.size() >= 1);
    const auto args = saved.last();
    QCOMPARE(args.at(0).toString(), QStringLiteral("item-1"));
    const QString loc = args.at(1).toString();
    QVERIFY2(cfi::parse(loc).valid(), qPrintable(loc));
    QVERIFY(loc.startsWith(QLatin1String("epubcfi(/6/")));
    QVERIFY(qAbs(args.at(2).toDouble() - progress) < 0.001);
    QVERIFY(!args.at(3).toBool());
}

void TstEbook::restoresSavedPosition()
{
    makeReader();
    openItem();
    for (int i = 0; i < 8; ++i) m_r->nextPage();
    const int spine = m_r->chapterSpine(), page = m_r->page();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->closeReader();
    QVERIFY(saved.size() >= 1);
    const QString loc = saved.last().at(1).toString();

    makeReader();                                // a fresh start, another session
    openItem(loc);
    QCOMPARE(m_r->chapterSpine(), spine);
    QCOMPARE(m_r->page(), page);
}

void TstEbook::autosavesAfterAPause()
{
    makeReader();
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->nextPage();
    QCOMPARE(saved.size(), 0);                   // not on every turn
    QTRY_VERIFY_WITH_TIMEOUT(saved.size() == 1, 4000);
    QTest::qWait(3000);
    QCOMPARE(saved.size(), 1);                   // and not again while nothing moved
}

void TstEbook::savesWhenTheAppLeavesTheForeground()
{
    makeReader();
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->nextPage();
    QCOMPARE(saved.size(), 0);                   // the 2.5 s pause has not passed
    emit qGuiApp->applicationStateChanged(Qt::ApplicationInactive);
    QCOMPARE(saved.size(), 1);                   // the UI process may be frozen or killed next: the place is saved now
    QVERIFY(cfi::parse(saved.last().at(1).toString()).valid());
    emit qGuiApp->applicationStateChanged(Qt::ApplicationSuspended);
    QCOMPARE(saved.size(), 1);                   // nothing moved since
}

void TstEbook::finishedAtTheLastPage()
{
    makeReader();
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    for (int i = 0; i < 400 && !(m_r->readProgress() > 0.999 && m_r->page() == m_r->pageCount() - 1 && m_r->chapterSpine() > 0); ++i) m_r->nextPage();
    m_r->closeReader();
    QVERIFY(saved.size() >= 1);
    QVERIFY(saved.last().at(3).toBool());
    QCOMPARE(saved.last().at(2).toDouble(), 1.0);
}

void TstEbook::audioPlayerEmptyingDoesNotCloseTheBook()
{
    makeReader();
    openItem();
    m_r->probe(QString());                       // the player reports "no book"
    QVERIFY(m_r->isOpen());
    QVERIFY(m_r->ebookOnly());
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->nextPage();
    m_r->closeReader();
    QVERIFY(saved.size() >= 1);
}

void TstEbook::playerBookChangeDoesNotCloseTheBook()
{
    makeReader();
    openItem();
    m_r->nextPage();
    const int spine = m_r->chapterSpine(), page = m_r->page();
    m_r->probe(QStringLiteral("some-audiobook"));  // a media button or Android Auto starts another book: the ebook stays
    QVERIFY(m_r->ebookOnly());
    QVERIFY(m_r->isOpen());
    QCOMPARE(m_r->chapterSpine(), spine);
    QCOMPARE(m_r->page(), page);
    m_r->probe(QStringLiteral("another-audiobook"));
    QVERIFY(m_r->isOpen());
}

void TstEbook::jumpingToTheEndIsNotFinished()
{
    for (int how = 0; how < 3; ++how) {
        makeReader();
        openItem();
        QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
        if (how == 0) m_r->bookEnd();
        else if (how == 1) { m_r->goToToc(m_r->toc().size() - 1); m_r->chapterEnd(); }
        else { m_r->bookEnd(); m_r->prevPage(); m_r->bookEnd(); }   // a step back, then a jump to the end again
        QVERIFY(m_r->atChapterEnd());
        m_r->closeReader();
        QVERIFY(saved.size() >= 1);
        for (const auto &args : saved) QVERIFY2(!args.at(3).toBool(), qPrintable(QStringLiteral("jump %1").arg(how)));
    }
}

void TstEbook::finishedIsReportedOncePerArrival()
{
    makeReader();
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    for (int i = 0; i < 400 && !(m_r->chapterSpine() > 0 && m_r->atChapterEnd() && m_r->readProgress() > 0.999); ++i) m_r->nextPage();
    m_r->closeReader();
    QCOMPARE(saved.size(), 1);
    QVERIFY(saved.last().at(3).toBool());
    // read it again from the end without moving: nothing is sent a second time
    m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
    m_r->openReader();
    QVERIFY(m_r->isOpen());
    m_r->closeReader();
    QCOMPARE(saved.size(), 1);
}

void TstEbook::plainReadWhileAudioPlaysDoesNotFollow()
{
    makeReader();
    m_r->probe(QStringLiteral("item-1"));            // the audiobook is loaded in the player
    openItem();                                      // "Read": plain ebook mode for the same item
    QVERIFY(m_r->ebookOnly());
    QVERIFY(!m_r->following());
    m_r->nextPage();
    const int page = m_r->page(), spine = m_r->chapterSpine();
    const int rev = m_r->revision();
    for (double s = 0; s < 600; s += 7.5) m_r->onAudioPosition(s);   // the narrator keeps going
    QCOMPARE(m_r->page(), page);
    QCOMPARE(m_r->chapterSpine(), spine);
    QCOMPARE(m_r->revision(), rev);
    QVERIFY(m_r->currentSentence().isEmpty());       // no audio highlight in plain mode
    QVERIFY(m_r->isOpen());
}

void TstEbook::closingPlainReadRestoresReadAlong()
{
    makeReader();
    m_r->probe(QStringLiteral("item-1"));
    openItem();
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->nextPage();
    m_r->closeReader();
    QVERIFY(saved.size() >= 1);                      // the position was handed out
    QVERIFY(!m_r->isOpen());
    QVERIFY(!m_r->ebookOnly());                      // back to the audiobook's own state (Read Along probes again)
    // reading some other item does not get re-probed over
    m_r->probe(QStringLiteral("item-2"));
    m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-1"), fixture("tiny.epub"), {});
    m_r->openReader();
    m_r->closeReader();
    QVERIFY(m_r->ebookOnly());                       // the player holds item-2, so item-1 stays as it was
}

void TstEbook::asyncOpenParsesOffTheGuiThread()
{
    makeReader();
    m_r->setAsyncOpen(true);
    m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-1"), fixture("tiny.epub"), {});
    QVERIFY(m_r->parsing());                         // returned at once; the book is not there yet
    QVERIFY(!m_r->isOpen());
    m_r->openReader();                               // asking meanwhile only records the wish
    QTRY_VERIFY(m_r->isOpen());
    QVERIFY(!m_r->parsing());
    // a broken book is reported from the worker too
    m_r->openEbookItem(QStringLiteral("item-3"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-3"), QByteArray("not an epub"), {});
    QTRY_VERIFY(m_r->status().contains(QLatin1String("Cannot open")));
    QVERIFY(!m_r->isOpen());
}

void TstEbook::asyncOpenDropsAStaleBook()
{
    makeReader();
    m_r->setAsyncOpen(true);
    m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-1"), fixture("tiny.epub"), {});
    // the user opens another book before the first is parsed
    m_r->openEbookItem(QStringLiteral("item-2"), QStringLiteral("epub"));
    QVERIFY(!m_r->parsing());
    QTest::qWait(300);                               // the first result arrives and must be ignored
    QVERIFY(!m_r->isOpen());
    QVERIFY(m_r->busy());                            // still waiting for item-2's download
    m_r->onEbookData(QStringLiteral("item-2"), fixture("tiny.epub"), {});
    QTRY_VERIFY(m_r->isOpen());
    // closing the reader mid-parse drops the result as well
    m_r->openEbookItem(QStringLiteral("item-4"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-4"), fixture("tiny.epub"), {});
    m_r->closeReader();
    m_r->openEbookItem(QStringLiteral("item-5"), QStringLiteral("epub"));
    QTest::qWait(300);
    QVERIFY(!m_r->isOpen());
}

void TstEbook::nonEpubIsExplained()
{
    makeReader();
    QSignalSpy asked(m_r.get(), &ReaderController::ebookRequested);
    m_r->openEbookItem(QStringLiteral("item-2"), QStringLiteral("pdf"));
    QCOMPARE(asked.size(), 0);                   // nothing is downloaded
    QVERIFY(m_r->status().contains(QLatin1String("EPUB")));
    QVERIFY(m_r->status().contains(QLatin1String("PDF")));
    QVERIFY(!m_r->isOpen());
}

void TstEbook::failureIsShown()
{
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-3"), QStringLiteral("epub"));
    QVERIFY(m_r->busy());
    m_r->onEbookFailed(QStringLiteral("other"), QStringLiteral("ignored"));     // a stale answer for another book
    QVERIFY(m_r->busy());
    m_r->onEbookFailed(QStringLiteral("item-3"), QStringLiteral("Cannot reach server"));
    QVERIFY(!m_r->busy());
    QVERIFY(m_r->status().contains(QLatin1String("Cannot reach server")));
    m_r->onEbookData(QStringLiteral("item-3"), QByteArray("not an epub"), {});
    QVERIFY(!m_r->isOpen());
}

// calibre layout: a one-page cover, a title page, a copyright page, then the story (a long one).
static QByteArray calibreBook(const epubmaker::Options &o)
{
    return epubmaker::make({{QStringLiteral("Cover"), QStringLiteral("<p>COVERPAGE</p>")},
                            {QStringLiteral("Title"), QStringLiteral("<p>TITLEPAGE by Someone. ") + QString(QStringLiteral("Dedication and notes. ")).repeated(60) + QStringLiteral("</p>")},
                            {QStringLiteral("Copyright"), QStringLiteral("<p>COPYRIGHT all rights reserved. ") + QString(QStringLiteral("Publisher details. ")).repeated(60) + QStringLiteral("</p>")},
                            {QStringLiteral("Chapter 1"), QStringLiteral("<p>CHAPTERONE starts here. ") + QString(QStringLiteral("Words of the story go on and on. ")).repeated(400) + QStringLiteral("</p>")}}, o);
}

static QByteArray coverBook(const epubmaker::Options &o)
{
    return epubmaker::make({{QStringLiteral("Cover"), QStringLiteral("<p>COVERPAGE</p>")},
                            {QStringLiteral("Title"), QStringLiteral("<p>TITLEPAGE</p>")},
                            {QStringLiteral("Chapter 1"), QStringLiteral("<p>CHAPTERONE starts here.</p>")}}, o);
}

void TstEbook::failedOpenOffersRetry()
{
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-3"), QStringLiteral("epub"));
    QVERIFY(m_r->busy());
    QVERIFY(!m_r->failed());                      // still downloading: no error yet
    m_r->onEbookFailed(QStringLiteral("item-3"), QStringLiteral("timed out"));
    QVERIFY(m_r->failed());
    QVERIFY(!m_r->isOpen());
    QVERIFY(!m_r->status().isEmpty());
    // a file that is not an EPUB is an error too
    m_r->retry();
    m_r->onEbookData(QStringLiteral("item-3"), QByteArray("garbage"), {});
    QVERIFY(m_r->failed());
    QVERIFY(m_r->status().contains(QLatin1String("Cannot open the book")));
}

void TstEbook::retryReopensTheSameBook()
{
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-4"), QStringLiteral("epub"));
    m_r->onEbookFailed(QStringLiteral("item-4"), QStringLiteral("offline"));
    QVERIFY(m_r->failed());
    QSignalSpy asked(m_r.get(), &ReaderController::ebookRequested);
    m_r->retry();
    QCOMPARE(asked.size(), 1);                    // asked for the same item again
    QCOMPARE(asked.first().first().toString(), QStringLiteral("item-4"));
    QVERIFY(m_r->busy());
    QVERIFY(!m_r->failed());
    m_r->onEbookData(QStringLiteral("item-4"), fixture("tiny.epub"), {});
    m_r->openReader();
    QVERIFY(m_r->isOpen());
    QVERIFY(!m_r->failed());
}

void TstEbook::emptyItemIdIsAnError()
{
    makeReader();
    QSignalSpy asked(m_r.get(), &ReaderController::ebookRequested);
    m_r->openEbookItem(QString(), QStringLiteral("epub"));      // a merged entry that lost its ebook item must not look like an empty book
    QCOMPARE(asked.size(), 0);
    QVERIFY(!m_r->isOpen());
    QVERIFY(m_r->status().contains(QLatin1String("no ebook")));
    QVERIFY(m_r->failed());
}

void TstEbook::unsupportedFormatHasNoRetry()
{
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-2"), QStringLiteral("pdf"));
    QVERIFY(!m_r->status().isEmpty());
    QVERIFY(!m_r->failed());
}

void TstEbook::startSpineFromGuide()
{
    epubmaker::Options o;
    o.guideText = 2;
    auto b = EpubBook::open(coverBook(o));
    QVERIFY(b);
    QCOMPARE(b->startSpine(), 2);
    auto plain = EpubBook::open(coverBook({}));
    QVERIFY(plain);
    QCOMPARE(plain->startSpine(), -1);
}

void TstEbook::startSpineFromLandmarks()
{
    epubmaker::Options o;
    o.landmarkBody = 2;
    auto b = EpubBook::open(coverBook(o));
    QVERIFY(b);
    QCOMPARE(b->startSpine(), 2);
}

void TstEbook::opensAtTheBeginningNotTheCover()
{
    // A calibre-style book: cover and title page first, then the story. With no saved place it opens at the story.
    makeReader();
    epubmaker::Options o;
    o.guideText = 2;
    m_r->openEbookItem(QStringLiteral("item-5"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-5"), coverBook(o), {});
    m_r->openReader();
    QVERIFY(m_r->isOpen());
    QCOMPARE(m_r->chapterSpine(), 2);
    QVERIFY(m_r->pageText().contains(QLatin1String("CHAPTERONE")));
    // without a mark the first document is still where it opens
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-6"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-6"), coverBook({}), {});
    m_r->openReader();
    QCOMPARE(m_r->chapterSpine(), 0);
}

void TstEbook::savedPlaceBeatsTheBeginning()
{
    // a place read from (here: the title page after the cover, well past 0.5%) is kept
    makeReader();
    epubmaker::Options o;
    o.guideText = 3;
    m_r->openEbookItem(QStringLiteral("item-7"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-7"), calibreBook(o), QStringLiteral("epubcfi(/6/6!)"));   // spine 2, a front-matter page
    m_r->openReader();
    QCOMPARE(m_r->chapterSpine(), 2);
    QVERIFY(m_r->frontMatter());
}

void TstEbook::unreadCoverPositionOpensAtTheStart()
{
    // The owner's bug: an earlier open that never paged saved the cover (spine 0, top); it must not beat the start mark.
    makeReader();
    epubmaker::Options o;
    o.guideText = 3;
    m_r->openEbookItem(QStringLiteral("item-8"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-8"), calibreBook(o), QStringLiteral("epubcfi(/6/2!)"));
    m_r->openReader();
    QVERIFY(m_r->isOpen());
    QCOMPARE(m_r->chapterSpine(), 3);
    QVERIFY(!m_r->frontMatter());
    QVERIFY(!m_r->canGoToStart());
    makeReader();
    m_r->openEbookItem(QStringLiteral("item-9"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-9"), calibreBook(o), QStringLiteral("epubcfi(/6/2!/4/2)"));
    m_r->openReader();
    QCOMPARE(m_r->chapterSpine(), 3);
}

void TstEbook::openingWithoutPagingSavesNothing()
{
    makeReader();
    epubmaker::Options o;
    o.guideText = 3;
    QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
    m_r->openEbookItem(QStringLiteral("item-10"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-10"), calibreBook(o), {});
    m_r->openReader();
    QCOMPARE(m_r->chapterSpine(), 3);
    m_r->closeReader();
    QCOMPARE(saved.count(), 0);            // an opening nobody paged is not a reading position
    // once the user moves it is saved
    makeReader();
    QSignalSpy saved2(m_r.get(), &ReaderController::progressChanged);
    m_r->openEbookItem(QStringLiteral("item-11"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-11"), calibreBook(o), {});
    m_r->openReader();
    m_r->prevChapter();
    m_r->closeReader();
    QVERIFY(saved2.count() >= 1);
}

void TstEbook::startOfStoryAction()
{
    makeReader();
    epubmaker::Options o;
    o.guideText = 3;
    m_r->openEbookItem(QStringLiteral("item-12"), QStringLiteral("epub"));
    m_r->onEbookData(QStringLiteral("item-12"), calibreBook(o), QStringLiteral("epubcfi(/6/4!)"));   // the title page
    m_r->openReader();
    QCOMPARE(m_r->chapterSpine(), 1);
    QVERIFY(m_r->frontMatter());
    QVERIFY(m_r->canGoToStart());
    m_r->goToStart();
    QCOMPARE(m_r->chapterSpine(), 3);
    QVERIFY(!m_r->frontMatter());
    QVERIFY(!m_r->canGoToStart());
    QVERIFY(m_r->pageText().contains(QLatin1String("CHAPTERONE")));
}

QTEST_MAIN(TstEbook)
#include "tst_ebook.moc"
