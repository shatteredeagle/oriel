// SPDX-License-Identifier: MIT
// Gaps in the word map (stretches of audio with no points): detection, hold, jump after a gap, outlier rejection and the
// audioInGap property. The gappy map is made from the tiny fixture in code: points 60.. are moved 100 s later (gap one,
// 21.65 s to 122.0 s) and points 100.. a further 50 s (gap two, 122+... to 188.0 s).
#include "alignment.h"
#include "mock_bb.h"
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

static constexpr int kGap1 = 60;     // first point after gap one
static constexpr int kGap2 = 100;    // first point after gap two (also the first of chapter two)

static QByteArray gappyMap()
{
    QJsonObject o = QJsonDocument::fromJson(fixture("tiny-wordmap.json")).object();
    QJsonArray pts = o.value(QStringLiteral("points")).toArray(), out;
    for (int i = 0; i < pts.size(); ++i) {
        QJsonArray p = pts[i].toArray();
        p[0] = p[0].toDouble() + (i >= kGap1 ? 100.0 : 0.0) + (i >= kGap2 ? 50.0 : 0.0);
        out.append(p);
    }
    o[QStringLiteral("points")] = out;
    return QJsonDocument(o).toJson();
}

struct MemStore : ITokenStore {
    QHash<QString, QString> data;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(data.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { data[a] = t; cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { data.remove(a); cb({}); }
};

class TstGap : public QObject {
    Q_OBJECT
    MockBb *m_srv = nullptr;
    QTemporaryDir m_dir;
    MemStore m_store;
    std::unique_ptr<QSettings> m_settings;
    std::unique_ptr<ReaderController> m_r;
    WordMap m_map;

    void openReader()
    {
        m_settings = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s%1.ini").arg(QRandomGenerator::global()->generate())), QSettings::IniFormat);
        ReaderController::Options o;
        o.settings = m_settings.get();
        o.tokenStore = &m_store;
        o.cacheDir = m_dir.filePath(QStringLiteral("cache"));
        m_r = std::make_unique<ReaderController>(o);
        m_r->saveServer(m_srv->base().toString(), QStringLiteral("alice"), QStringLiteral("pw"));
        m_r->setViewport(260, 120, 1);
        m_r->setFontSize(13);
        m_r->probe(QStringLiteral("fixture-book"));
        QTRY_VERIFY(m_r->available());
        m_r->openReader();
        QTRY_VERIFY(m_r->isOpen());
    }
    double t(int point) const { return m_map.timeAt(point); }
private slots:
    void initTestCase()
    {
        m_map = WordMap::parse(gappyMap());
        QVERIFY(m_map.isValid());
        m_srv = new MockBb;
        const QByteArray epub = fixture("tiny.epub");
        m_srv->routes["GET /koreader/device-sync/manifest"] = {{200, QJsonDocument(QJsonObject{{"books", QJsonArray{QJsonObject{
            {"abs_id", "fixture-book"}, {"title", "T"}, {"size", epub.size()}, {"content_hash", "h"},
            {"download_path", "/koreader/device-sync/books/fixture-book/download"}}}}}).toJson()}};
        m_srv->routes["GET /koreader/device-sync/books/fixture-book/download"] = {{200, epub, "application/epub+zip"}};
        m_srv->routes["GET /koreader/device-sync/books/fixture-book/word-map"] = {{200, gappyMap(), "application/json", "\"e1\""}};
        m_srv->routes["POST /koreader/device-sync/books/fixture-book/sync-now"] = {{202, "{}"}};
    }
    void cleanupTestCase() { delete m_srv; }

    void detectionBoundaries();
    void aligmentGapIsConfigurable();
    void holdsPositionInsideGap();
    void audioInGapPropertySignals();
    void inGapFalseWhenNotFollowing();
    void jumpAfterGapIsOnePageChange();
    void outlierBehindIsIgnored();
    void twoAgreeingPointsMoveBack();
    void normalFlowIsUnchanged();
};

void TstGap::detectionBoundaries()
{
    const double last = t(kGap1 - 1), next = t(kGap1);
    QVERIFY(next - last > 90);
    QVERIFY(!m_map.inGap(last, kGapSeconds));                 // on a point
    QVERIFY(!m_map.inGap(last + 0.3, kGapSeconds));           // normal word spacing
    QVERIFY(!m_map.inGap(last + kGapSeconds, kGapSeconds));   // exactly N s: not yet a gap
    QVERIFY(m_map.inGap(last + kGapSeconds + 0.01, kGapSeconds));
    QVERIFY(m_map.inGap(next - 0.01, kGapSeconds));           // right before the next point
    QVERIFY(!m_map.inGap(next, kGapSeconds));                 // the next point ends it
    // before the first point and after the last one are not gaps (credits are handled as AfterEnd)
    QVERIFY(!m_map.inGap(0.0, kGapSeconds));
    QVERIFY(!m_map.inGap(m_map.timeAt(m_map.pointCount() - 1) + 500, kGapSeconds));
    // second gap
    QVERIFY(m_map.inGap(t(kGap2 - 1) + 25, kGapSeconds));
    QVERIFY(!m_map.inGap(t(kGap2), kGapSeconds));
}

void TstGap::aligmentGapIsConfigurable()
{
    auto book = EpubBook::open(fixture("tiny.epub"));
    QVERIFY(book);
    auto map = std::make_shared<WordMap>(m_map);
    Alignment a(map, book.get(), [](int) -> const ChapterDocument * { return nullptr; });
    QCOMPARE(a.gapSeconds(), kGapSeconds);
    const double s = t(kGap1 - 1) + 10;
    QVERIFY(!a.inGap(s));
    a.setGapSeconds(5);
    QVERIFY(a.inGap(s));
}

void TstGap::holdsPositionInsideGap()
{
    openReader();
    // walk up to the last point before gap one
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    const int page = m_r->page(), spine = m_r->chapterSpine();
    const TextRange range = m_r->currentSentenceRange();
    QVERIFY(range.valid());
    QSignalSpy pages(m_r.get(), &ReaderController::pageChanged);
    QSignalSpy chapters(m_r.get(), &ReaderController::chapterChanged);
    // 20 s after the last point is still normal; further in is a gap; nothing moves anywhere in it
    for (double s = t(kGap1 - 1) + 1; s < t(kGap1); s += 7.3) {
        m_r->onAudioPosition(s);
        QCOMPARE(m_r->page(), page);
        QCOMPARE(m_r->chapterSpine(), spine);
        QCOMPARE(m_r->currentSentenceRange().start, range.start);
        QVERIFY(m_r->following());
    }
    QCOMPARE(pages.count(), 0);
    QCOMPARE(chapters.count(), 0);
    // the first point after the gap moves on normally
    m_r->onAudioPosition(t(kGap1));
    QVERIFY(m_r->currentSentenceRange().start >= range.start);
    QVERIFY(m_r->page() >= page);
}

void TstGap::audioInGapPropertySignals()
{
    openReader();
    QSignalSpy sp(m_r.get(), &ReaderController::audioInGapChanged);
    QVERIFY(!m_r->audioInGap());
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    QVERIFY(!m_r->audioInGap());
    QCOMPARE(sp.count(), 0);
    m_r->onAudioPosition(t(kGap1 - 1) + 15);     // inside the margin
    QVERIFY(!m_r->audioInGap());
    m_r->onAudioPosition(t(kGap1 - 1) + 30);
    QVERIFY(m_r->audioInGap());
    QCOMPARE(sp.count(), 1);
    m_r->onAudioPosition(t(kGap1 - 1) + 60);     // still in it: no second signal
    QCOMPARE(sp.count(), 1);
    m_r->onAudioPosition(t(kGap1));
    QVERIFY(!m_r->audioInGap());
    QCOMPARE(sp.count(), 2);
    // closing the reader clears it
    m_r->onAudioPosition(t(kGap2 - 1) + 30);
    QVERIFY(m_r->audioInGap());
    m_r->closeReader();
    QVERIFY(!m_r->audioInGap());
}

void TstGap::inGapFalseWhenNotFollowing()
{
    openReader();
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    m_r->onAudioPosition(t(kGap1 - 1) + 40);
    QVERIFY(m_r->audioInGap());
    QSignalSpy sp(m_r.get(), &ReaderController::audioInGapChanged);
    m_r->nextPage();                              // the user leaves follow mode
    QVERIFY(!m_r->following());
    QVERIFY(!m_r->audioInGap());
    QCOMPARE(sp.count(), 1);
    m_r->jumpToAudio();                           // back; the audio is still in the gap
    QVERIFY(m_r->following());
    QVERIFY(m_r->audioInGap());
    QCOMPARE(sp.count(), 2);
    // no map at all
    m_r->closeReader();
    m_r->probe(QStringLiteral("other"));
    QVERIFY(!m_r->audioInGap());
}

void TstGap::jumpAfterGapIsOnePageChange()
{
    openReader();
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    m_r->onAudioPosition(t(kGap1 - 1) + 60);
    const int heldPage = m_r->page();
    QCOMPARE(m_r->chapterSpine(), 1);
    // gap two ends in chapter two: more than two pages ahead, straight to the right page in one step
    m_r->onAudioPosition(t(kGap2 - 1) + 30);
    QCOMPARE(m_r->page(), heldPage);
    QSignalSpy pages(m_r.get(), &ReaderController::pageChanged);
    QSignalSpy chapters(m_r.get(), &ReaderController::chapterChanged);
    m_r->onAudioPosition(t(kGap2));
    QCOMPARE(m_r->chapterSpine(), 2);
    QCOMPARE(chapters.count(), 1);
    QVERIFY(pages.count() <= 1);
    QVERIFY(m_r->following());
    QVERIFY(!m_r->currentSentence().isEmpty());
    // the same within a chapter: from the held word at the end of gap one's start to its end
    openReader();
    for (int i = 0; i < 10; ++i) m_r->onAudioPosition(t(i));
    const int p0 = m_r->page();
    m_r->onAudioPosition(t(kGap1 - 1) + 60);     // gap one starts at point 59, held far from point 60? same chapter
    QSignalSpy pages2(m_r.get(), &ReaderController::pageChanged);
    m_r->onAudioPosition(t(kGap1));
    QVERIFY(m_r->page() >= p0);
    QVERIFY(pages2.count() <= 1);
    QCOMPARE(m_r->chapterSpine(), 1);
}

void TstGap::outlierBehindIsIgnored()
{
    openReader();
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    const int page = m_r->page();
    const TextRange range = m_r->currentSentenceRange();
    m_r->onAudioPosition(t(kGap1 - 1) + 60);      // in the gap, held
    // the audio comes out of the gap at a point far behind the held text (a seek, or a bad point)
    m_r->onAudioPosition(t(2));
    QCOMPARE(m_r->page(), page);
    QCOMPARE(m_r->currentSentenceRange().start, range.start);
    m_r->onAudioPosition(t(2) + 0.1);             // the same point again does not count as a second one
    QCOMPARE(m_r->currentSentenceRange().start, range.start);
    // forward again, near the held place: normal flow
    m_r->onAudioPosition(t(kGap1));
    QVERIFY(m_r->currentSentenceRange().start >= range.start);
}

void TstGap::twoAgreeingPointsMoveBack()
{
    openReader();
    for (int i = 0; i < kGap1; ++i) m_r->onAudioPosition(t(i));
    const TextRange held = m_r->currentSentenceRange();
    m_r->onAudioPosition(t(kGap1 - 1) + 60);
    m_r->onAudioPosition(t(3));
    QCOMPARE(m_r->currentSentenceRange().start, held.start);
    m_r->onAudioPosition(t(4));                  // second, different point in the same place: believed
    QVERIFY(m_r->currentSentenceRange().start < held.start);
    QCOMPARE(m_r->page(), 0);
    // from here on it is normal flow again: the guard is off
    m_r->onAudioPosition(t(30));
    QVERIFY(m_r->currentSentenceRange().start > 0);
    const int at30 = m_r->currentSentenceRange().start;
    m_r->onAudioPosition(t(1));                  // a plain seek back inside the flow follows at once
    QVERIFY(m_r->currentSentenceRange().start < at30);
}

void TstGap::normalFlowIsUnchanged()
{
    openReader();
    int last = -1;
    for (int i = 0; i < kGap1; ++i) {
        m_r->onAudioPosition(t(i));
        QVERIFY(!m_r->audioInGap());
        QVERIFY(m_r->page() >= last);
        last = m_r->page();
    }
    // a seek back without any gap in between is not guarded
    m_r->onAudioPosition(t(1));
    QCOMPARE(m_r->page(), 0);
    QCOMPARE(m_r->currentSentence(), QStringLiteral("Mr. Alder opened the door."));
}

QTEST_MAIN(TstGap)
#include "tst_gap.moc"
