// SPDX-License-Identifier: MIT
// Continue between listening and reading, reader side: audio time <-> EPUB position through the word map (with the
// "nearest mapped place within a stated tolerance, else nothing" rule), the converter against a mock BookBridge, and the
// controller's adopted location (shown without being saved until the user moves, undoable).
#include "cfi.h"
#include "mock_bb.h"
#include "position_converter.h"
#include "reader_controller.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

// The fixture map with a hole: every point from `from` on moves `shift` seconds later.
static QByteArray mapWithGap(int from, double shift)
{
    QJsonObject o = QJsonDocument::fromJson(fixture("tiny-wordmap.json")).object();
    QJsonArray pts = o.value("points").toArray(), out;
    for (int i = 0; i < pts.size(); ++i) {
        QJsonArray p = pts[i].toArray();
        if (i >= from) p[0] = p[0].toDouble() + shift;
        out.append(p);
    }
    o["points"] = out;
    return QJsonDocument(o).toJson();
}

class TstContinue : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;

    std::unique_ptr<PositionConverter> converter(const QByteArray &mapJson = fixture("tiny-wordmap.json"))
    {
        auto c = std::make_unique<PositionConverter>();
        c->useSession(QStringLiteral("book"), std::make_shared<WordMap>(WordMap::parse(mapJson)), EpubBook::open(fixture("tiny.epub")));
        return c;
    }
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
    static QString cfiAt(int spine, const QString &path = QStringLiteral("/4/2/1:0")) { return cfi::make(spine, path); }

private slots:
    void audioToTextAndBack()
    {
        auto c = converter();
        const QVariantMap t = c->convertToText("book", 5.6);
        QVERIFY2(t.value("ok").toBool(), qPrintable(t.value("reason").toString()));
        QVERIFY(cfi::parse(t.value("cfi").toString()).valid());
        QCOMPARE(t.value("spine").toInt(), 1);
        const QVariantMap a = c->convertToAudio("book", t.value("cfi").toString());
        QVERIFY2(a.value("ok").toBool(), qPrintable(a.value("reason").toString()));
        QVERIFY2(qAbs(a.value("sec").toDouble() - 5.55) < 0.5, qPrintable(QString::number(a.value("sec").toDouble())));
        // the second chapter
        const QVariantMap t2 = c->convertToText("book", 40.0);
        QVERIFY(t2.value("ok").toBool());
        QCOMPARE(t2.value("spine").toInt(), 2);
        QVERIFY(qAbs(c->convertToAudio("book", t2.value("cfi").toString()).value("sec").toDouble() - 40.0) < 1.0);
    }
    void asyncRequestsBuildTheirChaptersOffThread()
    {
        auto sync = converter();
        const QVariantMap want = sync->convertToText("book", 5.6);
        QVERIFY(want.value("ok").toBool());
        auto c = converter();
        c->setAsyncBuild(true);
        QSignalSpy s(c.get(), &PositionConverter::converted);
        c->toText("t1", "book", 5.6);
        c->toAudio("t2", "book", want.value("cfi").toString());
        QCOMPARE(s.count(), 0);                       // returned at once: the chapters are being built
        QTRY_COMPARE(s.count(), 2);
        // the two requests are built on different threads, so they may be answered in either order: match them by tag
        QVariantMap r1, r2;
        for (const auto &args : s) {
            if (args.at(0).toString() == QLatin1String("t1")) r1 = args.at(1).toMap();
            else if (args.at(0).toString() == QLatin1String("t2")) r2 = args.at(1).toMap();
        }
        QCOMPARE(r1.value("cfi").toString(), want.value("cfi").toString());
        QVERIFY(r2.value("ok").toBool());
        QVERIFY(qAbs(r2.value("sec").toDouble() - 5.55) < 0.5);
        // a session replaced while a chapter is being built: the answer is a failure, never a result from the old book
        QSignalSpy s2(c.get(), &PositionConverter::converted);
        c->toText("t3", "book", 40.0);
        c->useSession(QStringLiteral("other"), std::make_shared<WordMap>(WordMap::parse(fixture("tiny-wordmap.json"))), EpubBook::open(fixture("tiny.epub")));
        QTRY_COMPARE(s2.count(), 1);
        QVERIFY(!s2.at(0).at(1).toMap().value("ok").toBool());
    }
    void noSessionIsNoConversion()
    {
        PositionConverter c;
        QCOMPARE(c.convertToText("book", 5).value("reason").toString(), QString("no-word-map"));
        QCOMPARE(c.convertToAudio("book", cfiAt(1)).value("reason").toString(), QString("no-word-map"));
        QSignalSpy s(&c, &PositionConverter::converted);   // and with no server configured the request answers at once
        c.toText("t1", "book", 5);
        QCOMPARE(s.count(), 1);
        QCOMPARE(s.at(0).at(1).toMap().value("reason").toString(), QString("no-server"));
    }
    void audioInAGapIsNotConvertedUnlessAMappedPlaceIsNear()
    {
        auto c = converter(mapWithGap(40, 300));   // points 0..39 end at 14.65 s, the rest start at 315 s
        QVERIFY(c->convertToText("book", 14.65 + 5).value("ok").toBool());            // 5 s after the last point before the hole: its word
        QVERIFY(c->convertToText("book", 14.65 + kNearSeconds - 0.1).value("ok").toBool());   // right at the tolerance
        QCOMPARE(c->convertToText("book", 14.65 + kNearSeconds + 5).value("reason").toString(), QString("gap"));
        QCOMPARE(c->convertToText("book", 150).value("reason").toString(), QString("gap"));      // the middle of the hole
        const QVariantMap before = c->convertToText("book", 315 - 12);                 // 12 s before the next point: that word
        QVERIFY(before.value("ok").toBool());
        QCOMPARE(c->convertToText("book", 315 - 60).value("reason").toString(), QString("gap"));
        QCOMPARE(c->convertToText("book", 400).value("reason").toString(), QString("gap"));      // long after the last point (credits)
        QCOMPARE(c->convertToText("book", 0.0).value("ok").toBool(), true);           // 1 s before the first point: within tolerance
    }
    void textFarFromAMappedPlaceIsNotConverted()
    {
        auto c = converter(mapWithGap(0, 0));
        // an unmapped chapter (the nav document, spine 0) and a bad CFI
        QCOMPARE(c->convertToAudio("book", cfiAt(0)).value("reason").toString(), QString("gap"));
        QCOMPARE(c->convertToAudio("book", "page 12").value("reason").toString(), QString("bad-cfi"));
        QCOMPARE(c->convertToAudio("book", cfiAt(99)).value("reason").toString(), QString("bad-cfi"));
        // the tolerance in characters, on the table itself: remove the middle of chapter 1 from the map
        QJsonObject o = QJsonDocument::fromJson(fixture("tiny-wordmap.json")).object();
        QJsonArray pts = o.value("points").toArray(), kept;
        for (int i = 0; i < pts.size(); ++i)
            if (i < 14 || i > 36) kept.append(pts[i]);          // a hole in the text of chapter 1 (points 14..36)
        o["points"] = kept;
        auto d = converter(QJsonDocument(o).toJson());
        // the middle of the hole is further from a mapped word than 40 characters on either side ...
        const QVariantMap al = d->convertToAudio("book", cfiAt(1, "/4/6/1:50"));
        QVERIFY(al.value("ok").toBool());                          // ... but the default tolerance (2000 characters) still reaches it
        // pure table check with a small tolerance
        const WordMap m = WordMap::parse(QJsonDocument(o).toJson());
        auto book = EpubBook::open(fixture("tiny.epub"));
        std::shared_ptr<WordMap> sm = std::make_shared<WordMap>(m);
        auto doc = ChapterDocument::build(*book, 1, RenderOptions());
        const AlignmentTable t = AlignmentTable::build(m, 0, *doc);
        int dist = -1;
        const double near = t.secondsNear(t.offsetAtIndex(13) + 5, 40, &dist);
        QVERIFY(near >= 0);
        QVERIFY(dist <= 5);
        QCOMPARE(t.secondsNear((t.offsetAtIndex(13) + t.offsetAtIndex(14)) / 2, 1, &dist), -1.0);
        QVERIFY(t.offsetNear(1000, 1.0) == -1);                    // far outside the chapter's times
    }
    void wrongEpubIsRefusedNotMisconverted()
    {
        // (the check itself lives in onEpub; here the session path through a mock server)
        MockBb srv;
        QTemporaryDir cache;
        const QByteArray epub = fixture("tiny.epub");
        QJsonObject mo = QJsonDocument::fromJson(fixture("tiny-wordmap.json")).object();
        mo["epub"] = QJsonObject{{"sha256", "0000000000000000000000000000000000000000000000000000000000000000"}};
        srv.routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
            {"abs_id", "book"}, {"title", "T"}, {"filename", "t.epub"}, {"size", epub.size()}, {"content_hash", "h1"},
            {"download_path", "/koreader/device-sync/books/book/download"}}}}}).toJson()}};
        srv.routes["GET /koreader/device-sync/books/book/download"] = {{200, epub, "application/epub+zip"}};
        srv.routes["GET /koreader/device-sync/books/book/word-map"] = {{200, QJsonDocument(mo).toJson()}};
        PositionConverter c;
        c.client()->configure(srv.base(), "alice", "pw");
        c.client()->setCacheDir(cache.path());
        QSignalSpy s(&c, &PositionConverter::converted);
        c.toText("t", "book", 5.0);
        QTRY_COMPARE(s.count(), 1);
        QCOMPARE(s.at(0).at(1).toMap().value("reason").toString(), QString("differs"));
    }
    void throughTheControllerAndAMockServer()
    {
        MockBb srv;
        const QByteArray epub = fixture("tiny.epub");
        srv.routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
            {"abs_id", "book"}, {"title", "T"}, {"filename", "t.epub"}, {"size", epub.size()}, {"content_hash", "h1"},
            {"download_path", "/koreader/device-sync/books/book/download"}}}}}).toJson()}};
        srv.routes["GET /koreader/device-sync/books/book/download"] = {{200, epub, "application/epub+zip"}};
        srv.routes["GET /koreader/device-sync/books/book/word-map"] = {{200, fixture("tiny-wordmap.json")}};
        makeReader();
        m_r->saveServer(srv.base().toString(), "alice", "pw");
        QSignalSpy conv(m_r.get(), &ReaderController::positionConverted);
        m_r->convertPosition("tok1", "book", false, {}, 40.0);
        QTRY_COMPARE(conv.count(), 1);
        QCOMPARE(conv.at(0).at(0).toString(), QString("tok1"));
        const QVariantMap r1 = conv.at(0).at(1).toMap();
        QVERIFY2(r1.value("ok").toBool(), qPrintable(r1.value("reason").toString()));
        QCOMPARE(cfi::parse(r1.value("cfi").toString()).spineIndex, 2);
        m_r->convertPosition("tok2", "book", true, r1.value("cfi").toString(), 0);   // the session is cached: no second download
        QTRY_COMPARE(conv.count(), 2);
        QVERIFY(qAbs(conv.at(1).at(1).toMap().value("sec").toDouble() - 40.0) < 1.0);
        QCOMPARE(srv.count("GET /koreader/device-sync/books/book/download"), 1);
        // a title the server has no ebook for
        m_r->convertPosition("tok3", "other", false, {}, 5.0);
        QTRY_COMPARE(conv.count(), 3);
        QCOMPARE(conv.at(2).at(1).toMap().value("reason").toString(), QString("no-word-map"));
    }

    // ------------------------------------------------------------ the reader shows an adopted place without saving it
    void adoptedBeforeTheBookArrivesIsShownAndNotSaved()
    {
        makeReader();
        QSignalSpy asked(m_r.get(), &ReaderController::ebookRequested), adopted(m_r.get(), &ReaderController::locationAdopted),
            saved(m_r.get(), &ReaderController::progressChanged);
        m_r->openEbookItem("item-1", "epub");
        QVERIFY(m_r->adoptLocation("item-1", cfiAt(2), "Chapter 2"));
        m_r->onEbookData("item-1", fixture("tiny.epub"), cfiAt(1));   // the reader's own place: chapter 1
        QVERIFY(m_r->isOpen());
        QCOMPARE(m_r->chapterSpine(), 2);
        QCOMPARE(adopted.count(), 1);
        QCOMPARE(adopted.at(0).at(0).toString(), QString("Chapter 2"));
        QTest::qWait(2800);                                           // longer than the autosave pause
        m_r->closeReader();
        QCOMPARE(saved.count(), 0);                                   // nobody read from there: nothing reaches the server
    }
    void turningAPageMakesTheAdoptedPlaceTheReadingPosition()
    {
        makeReader();
        QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
        m_r->openEbookItem("item-1", "epub");
        m_r->onEbookData("item-1", fixture("tiny.epub"), cfiAt(1));
        QVERIFY(m_r->adoptLocation("item-1", cfiAt(2), "Chapter 2"));  // the book was already there: shown at once
        QCOMPARE(m_r->chapterSpine(), 2);
        QCOMPARE(saved.count(), 0);
        m_r->prevPage();                                              // the user reads on from there
        m_r->closeReader();
        QCOMPARE(saved.count(), 1);
        QVERIFY(saved.at(0).at(1).toString().startsWith("epubcfi(/6/"));
    }
    void undoGoesBackToTheOwnPlaceAndStillSavesNothing()
    {
        makeReader();
        QSignalSpy saved(m_r.get(), &ReaderController::progressChanged);
        m_r->openEbookItem("item-1", "epub");
        m_r->onEbookData("item-1", fixture("tiny.epub"), cfiAt(1));
        QVERIFY(m_r->adoptLocation("item-1", cfiAt(2), "Chapter 2"));
        m_r->restoreOwnLocation();
        QCOMPARE(m_r->chapterSpine(), 1);
        m_r->closeReader();
        QCOMPARE(saved.count(), 0);
    }
    void aReaderTheUserHasUsedIsNeverMoved()
    {
        makeReader();
        QSignalSpy adopted(m_r.get(), &ReaderController::locationAdopted);
        m_r->openEbookItem("item-1", "epub");
        m_r->onEbookData("item-1", fixture("tiny.epub"), cfiAt(1));
        m_r->goToToc(0);                                              // the user navigates
        QVERIFY(!m_r->adoptLocation("item-1", cfiAt(2), "Chapter 2"));
        QCOMPARE(adopted.count(), 0);
        QVERIFY(!m_r->adoptLocation("another-item", cfiAt(2), "x"));  // and another book is not this one
    }
    void theSamePlaceIsNotAnAdoption()
    {
        makeReader();
        QSignalSpy adopted(m_r.get(), &ReaderController::locationAdopted);
        m_r->openEbookItem("item-1", "epub");
        m_r->onEbookData("item-1", fixture("tiny.epub"), cfiAt(1, "/4/4/1:10"));
        QVERIFY(!m_r->adoptLocation("item-1", cfiAt(1, "/4/4/1:20"), "Chapter 1"));   // a few characters apart
        QCOMPARE(adopted.count(), 0);
    }
};

QTEST_MAIN(TstContinue)
#include "tst_continue.moc"
