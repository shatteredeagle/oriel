// SPDX-License-Identifier: MIT
// R3S-6: chapters are built on a pool thread. The GUI thread keeps running (heartbeat), a newer move replaces an older build,
// closing the reader or opening another book drops a running build, and search / read-aloud wait for a build instead of blocking.
#include "epub_maker.h"
#include "fake_tts.h"
#include "reader_controller.h"
#include "tts_reader.h"
#include <QElapsedTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

using namespace abp;

namespace {

struct MemStore : ITokenStore {
    void read(const QString &, std::function<void(const QString &, const QString &)> cb) override { cb({}, {}); }
    void write(const QString &, const QString &, std::function<void(const QString &)> cb) override { cb({}); }
    void remove(const QString &, std::function<void(const QString &)> cb) override { cb({}); }
};

// Longest time the event loop went without running a 5 ms timer while it was armed (the GUI thread was busy that long).
// INVARIANT under test: the chapter build / search runs off the GUI thread. If it ran on it, the loop would be blocked for the
// whole parse of 7.9 MB (hundreds of ms to seconds) in ONE gap. A fixed 75 ms limit also tripped on shared runners, where the
// OS itself deschedules the process for that long with no work going on. So the limit is relative to this machine: the longest
// idle gap measured over several windows (taken once, before any work, in initTestCase), times 6, and never below 200 ms.
static qint64 idleJitterMs();
static qint64 stallLimitMs() { return qMax<qint64>(200, 6 * idleJitterMs()); }

struct Heartbeat {
    QTimer t;
    QElapsedTimer clock;
    qint64 last = 0, worst = 0;
    Heartbeat()
    {
        t.setInterval(5);
        t.setTimerType(Qt::PreciseTimer);
        QObject::connect(&t, &QTimer::timeout, &t, [this] { const qint64 n = clock.elapsed(); worst = qMax(worst, n - last); last = n; });
    }
    void start() { clock.start(); last = 0; worst = 0; t.start(); }
    void note() { const qint64 n = clock.elapsed(); worst = qMax(worst, n - last); last = n; }   // call after a synchronous call into the reader
    qint64 stop() { note(); t.stop(); return worst; }
};

static qint64 idleJitterMs()
{
    static qint64 cached = -1;
    if (cached >= 0) return cached;
    cached = 0;
    for (int i = 0; i < 4; ++i) {
        Heartbeat beat;
        beat.start();
        QTest::qWait(300);
        cached = qMax(cached, beat.stop());
    }
    return cached;
}


// About 7.9 MB of XHTML: under the 8 MB source cap, over the 4 M character budget, so the chapter ends up as the "too large" notice,
// but only after the whole file was read and parsed.
QString pathologicalBody()
{
    QString b;
    const QString para = QStringLiteral("<p>") + QString(5000, QLatin1Char('x')) + QStringLiteral(" &amp; &eacute; </p>");
    while (b.toUtf8().size() < 7'900'000 - 400) b += para;
    return b;
}

}

class TstAsyncBuild : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    FakeTtsEngine *m_fake = nullptr;
    QByteArray m_epub;

    static QByteArray makeBook()
    {
        QList<QPair<QString, QString>> ch;
        ch << qMakePair(QStringLiteral("One"), QStringLiteral("<p>Alpha opens the book. Second sentence here.</p>"));
        ch << qMakePair(QStringLiteral("Two"), QStringLiteral("<p>Marker two begins here. ") + epubmaker::lorem(40000, 1) + QStringLiteral("</p>"));
        ch << qMakePair(QStringLiteral("Three"), QStringLiteral("<p>Third chapter holds the needle.</p><p>") + epubmaker::lorem(300, 2) + QStringLiteral("</p>"));
        ch << qMakePair(QStringLiteral("Four"), pathologicalBody());
        return epubmaker::make(ch);
    }
    void makeReader(bool tts = false)
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        m_fake = tts ? new FakeTtsEngine : nullptr;
        o.ttsEngine = m_fake;
        m_r = std::make_unique<ReaderController>(o);
        m_r->setAsyncBuild(true);
        m_r->setViewport(260, 120, 1);
    }
    void openBook()
    {
        m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
        m_r->onEbookData(QStringLiteral("item-1"), m_epub, QString());
        m_r->openReader();
        QTRY_VERIFY2(m_r->isOpen() && !m_r->chapterLoading() && m_r->chapterSpine() >= 0, "the first chapter shows");
        QVERIFY(!m_r->pageText().isEmpty());
    }

private slots:
    void initTestCase() { idleJitterMs(); m_epub = makeBook(); QVERIFY(m_epub.size() > 7'000'000); }

    void firstChapterIsBuiltInTheBackground()
    {
        makeReader();
        m_r->openEbookItem(QStringLiteral("item-1"), QStringLiteral("epub"));
        QSignalSpy loading(m_r.get(), &ReaderController::chapterLoadingChanged);
        m_r->onEbookData(QStringLiteral("item-1"), m_epub, QString());   // (the item was asked for to be opened: it opens now)
        m_r->openReader();
        QVERIFY(m_r->isOpen());
        QVERIFY(m_r->chapterLoading());                 // the placeholder ("Loading chapter…") shows
        QVERIFY(m_r->pageText().isEmpty());
        QTRY_VERIFY(!m_r->chapterLoading());
        QVERIFY(m_r->pageText().contains(QLatin1String("Alpha")));
        QVERIFY(loading.size() >= 2);                   // on, then off
    }

    void nextChapterKeepsTheOldPageUntilTheNewOneIsReady()
    {
        makeReader();
        openBook();
        QSignalSpy changed(m_r.get(), &ReaderController::chapterChanged);
        m_r->nextChapter();
        QVERIFY(m_r->chapterLoading());
        QCOMPARE(m_r->chapterSpine(), 0);               // still the old chapter
        QCOMPARE(changed.size(), 0);
        QTRY_VERIFY(!m_r->chapterLoading());
        QCOMPARE(m_r->chapterSpine(), 1);
        QVERIFY(m_r->pageText().contains(QLatin1String("Marker two")));
        // going back to the chapter just left needs no build
        m_r->prevChapter();                             // first to the top of this chapter (already there), then back
        m_r->prevChapter();
        QVERIFY(!m_r->chapterLoading());
        QCOMPARE(m_r->chapterSpine(), 0);
    }

    void aNewerMoveReplacesAChapterStillBeingBuilt()
    {
        makeReader();
        openBook();
        QList<int> shown;
        connect(m_r.get(), &ReaderController::chapterChanged, this, [&] { shown << m_r->chapterSpine(); });
        m_r->bookEnd();                                 // the 8 MB chapter ...
        QVERIFY(m_r->chapterLoading());
        m_r->goToToc(2);                                // ... then another one before it is done
        QTRY_VERIFY(!m_r->chapterLoading());
        QCOMPARE(m_r->chapterSpine(), 2);
        QTest::qWait(1500);                             // the first build ends and must not take over
        QCOMPARE(m_r->chapterSpine(), 2);
        QVERIFY(!shown.contains(3));
        QVERIFY(m_r->pageText().contains(QLatin1String("needle")) || m_r->pageText().contains(QLatin1String("Third")));
        disconnect(m_r.get(), nullptr, this, nullptr);
    }

    void closingTheReaderMidBuildShowsNothingLater()
    {
        makeReader();
        openBook();
        m_r->bookEnd();
        QVERIFY(m_r->chapterLoading());
        m_r->closeReader();
        QVERIFY(!m_r->chapterLoading());
        QVERIFY(!m_r->isOpen());
        QTest::qWait(1500);
        QVERIFY(!m_r->isOpen());
        QCOMPARE(m_r->chapterSpine(), 0);
        QVERIFY(!m_r->chapterLoading());
    }

    void openingAnotherBookMidBuildDropsTheBuild()
    {
        makeReader();
        openBook();
        m_r->bookEnd();
        QVERIFY(m_r->chapterLoading());
        m_r->openEbookItem(QStringLiteral("item-2"), QStringLiteral("epub"));   // resets the reader: the old book is gone
        QVERIFY(!m_r->chapterLoading());
        QTest::qWait(1500);                             // the build of the old book arrives and is ignored (no crash, nothing on show)
        QVERIFY(!m_r->isOpen());
        QCOMPARE(m_r->chapterSpine(), -1);
        QVERIFY(!m_r->chapterLoading());
    }

    void aPathologicalChapterDoesNotBlockTheEventLoop()
    {
        makeReader();
        openBook();
        Heartbeat beat;
        beat.start();
        m_r->bookEnd();                                 // 7.9 MB of XHTML
        beat.note();
        QVERIFY(m_r->chapterLoading());
        QTRY_VERIFY_WITH_TIMEOUT(!m_r->chapterLoading(), 60000);
        const qint64 worst = beat.stop();
        qInfo("longest GUI stall while the 7.9 MB chapter was built and shown: %lld ms", worst);
        QCOMPARE(m_r->chapterSpine(), 3);
        QVERIFY(m_r->chapterText().contains(QLatin1String("too large")));
        QVERIFY2(worst < stallLimitMs(), qPrintable(QStringLiteral("the event loop stalled for %1 ms (limit %2, idle jitter %3)").arg(worst).arg(stallLimitMs()).arg(idleJitterMs())));
    }

    void aBigChapterIsShownCorrectly()
    {
        makeReader();
        openBook();
        m_r->nextChapter();
        QTRY_VERIFY_WITH_TIMEOUT(!m_r->chapterLoading(), 30000);
        QVERIFY(m_r->pageCount() > 10);
        QVERIFY(m_r->chapterText().startsWith(QLatin1String("Marker two")));
        m_r->chapterEnd();
        QVERIFY(m_r->page() == m_r->pageCount() - 1);
    }

    void searchWaitsForChaptersInsteadOfBlocking()
    {
        makeReader();
        openBook();
        Heartbeat beat;
        beat.start();
        m_r->search(QStringLiteral("needle"));
        beat.note();
        QTRY_VERIFY_WITH_TIMEOUT(!m_r->searchRunning(), 60000);
        const qint64 worst = beat.stop();
        qInfo("longest GUI stall during the search: %lld ms", worst);
        QCOMPARE(m_r->searchCount(), 1);
        QCOMPARE(m_r->searchResults().first().toMap().value(QStringLiteral("spine")).toInt(), 2);
        QVERIFY2(worst < stallLimitMs(), qPrintable(QStringLiteral("the event loop stalled for %1 ms (limit %2, idle jitter %3)").arg(worst).arg(stallLimitMs()).arg(idleJitterMs())));
    }

    void readAloudContinuesIntoTheChapterThatIsBeingBuilt()
    {
        makeReader(true);
        openBook();
        TtsReader *tts = m_r->tts();
        tts->start();
        QVERIFY(tts->speaking());
        // finish sentences until the speech reaches the end of chapter one; the next chapter is built in the background
        for (int i = 0; i < 6 && !m_r->chapterLoading() && !(m_fake->spoken.last().contains(QLatin1String("Marker"))); ++i) m_fake->finishCurrent();
        QTRY_VERIFY_WITH_TIMEOUT(m_fake->spoken.last().contains(QLatin1String("Marker two")), 30000);
        QCOMPARE(m_r->chapterSpine(), 1);
        QVERIFY(tts->speaking());
        // a manual move while it waits stops the speech and nothing is spoken from the chapter that arrives later
        m_fake->finishCurrent();
        tts->stop();
        const int n = int(m_fake->spoken.size());
        QTest::qWait(200);
        QCOMPARE(int(m_fake->spoken.size()), n);
    }
};

QTEST_MAIN(TstAsyncBuild)
#include "tst_async_build.moc"
