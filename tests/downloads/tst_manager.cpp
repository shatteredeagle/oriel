// SPDX-License-Identifier: MIT
#include "mock_http.h"
#include "abs_item_source.h"
#include "download_manager.h"
#include "download_model.h"
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static const QByteArray kSecret = "SECRET-TOKEN-123";

class FakeSource : public IDownloadSource {
public:
    QString base;
    QMap<QString, DownloadPlan> plans;
    QStringList asked;
    bool failPlans = false;
    int authFailPlans = 0;   // the next N plan requests answer "Not authorised (HTTP 401)" (an expired token)
    bool isReady = true;
    bool ready() const override { return isReady; }
    void setReady(bool r) { isReady = r; if (r) emit readyChanged(); }
    void requestPlan(const QString &id) override
    {
        asked << id;
        QTimer::singleShot(0, this, [this, id] {
            if (authFailPlans > 0) { --authFailPlans; emit planFailed(id, "Not authorised (HTTP 401)"); return; }
            if (failPlans || !plans.contains(id)) emit planFailed(id, "no such book");
            else emit planReady(plans.value(id));
        });
    }
    void authorize(QNetworkRequest &req) const override { req.setRawHeader("Authorization", "Bearer " + kSecret); }
};

static QByteArray slurp(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }

class TstManager : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    MockHttp *http = nullptr;
    FakeSource *src = nullptr;
    QByteArray t1, t2, cover;
    QString root;
    int seq = 0;

    DownloadPlan plan(const QString &id, bool token = true)
    {
        DownloadPlan p;
        p.bookId = id; p.title = "Title " + id; p.author = "Author"; p.narrator = "Narr";
        const QString q = token ? "?token=" + QString::fromLatin1(kSecret) : QString();
        p.coverUrl = QUrl(http->base() + "/" + id + "/cover" + q);
        for (int i = 0; i < 2; ++i) {
            PlanTrack t;
            t.track.index = i + 1;
            t.track.startOffsetSec = i * 100.0;
            t.track.durationSec = 100;
            t.track.mime = "audio/mpeg";
            t.track.url = QUrl(http->base() + "/" + id + "/t" + QString::number(i + 1) + ".mp3" + q);
            t.sizeBytes = (i ? t2 : t1).size();
            t.fileName = "Part " + QString::number(i + 1) + ".mp3";
            p.tracks.push_back(t);
        }
        return p;
    }
    void serve(const QString &id)
    {
        http->routes[("/" + id + "/t1.mp3").toLatin1()].body = t1;
        http->routes[("/" + id + "/t2.mp3").toLatin1()].body = t2;
        http->routes[("/" + id + "/cover").toLatin1()].body = cover;
        src->plans[id] = plan(id);
    }
    MockHttp::Route &route(const QString &id, int track) { return http->routes[("/" + id + "/t" + QString::number(track) + ".mp3").toLatin1()]; }
    QString newBook() { QString id = "book" + QString::number(++seq); serve(id); return id; }
    std::unique_ptr<DownloadManager> mgr() { return std::make_unique<DownloadManager>(src, root); }
    static bool waitFor(std::function<bool()> c, int ms = 15000) { QElapsedTimer t; t.start(); while (!c() && t.elapsed() < ms) QTest::qWait(10); return c(); }
    static bool waitState(DownloadManager &m, const QString &id, DownloadInfo::State s, int ms = 15000)
    { return waitFor([&] { return m.info(id).state == s; }, ms); }
    QString indexText() { return QString::fromUtf8(slurp(root + "/index.json")); }

private slots:
    void initTestCase()
    {
        t1 = MockHttp::pattern(300 * 1024, 1);
        t2 = MockHttp::pattern(200 * 1024, 2);
        cover = MockHttp::pattern(4096, 3);
        qRegisterMetaType<abp::DownloadPlan>();
    }
    void init()
    {
        delete http; delete src;
        http = new MockHttp; src = new FakeSource;
        http->requiredToken = kSecret;
        root = tmp.path() + "/r" + QString::number(++seq);
    }
    void cleanup() { }

    void downloadsAndFinalizes()
    {
        const QString id = newBook();
        auto m = mgr();
        QSignalSpy done(m.get(), &DownloadManager::finished);
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QCOMPARE(done.count(), 1);
        const DownloadInfo i = m->info(id);
        QCOMPARE(i.bytesTotal, qint64(t1.size() + t2.size()));
        QCOMPARE(i.bytesDone, i.bytesTotal);
        QCOMPARE(i.progress, 1.0);
        QCOMPARE(i.title, QString("Title " + id));
        const QString dir = m->bookDir(id);
        QCOMPARE(slurp(dir + "/track-000-1.mp3"), t1);
        QCOMPARE(slurp(dir + "/track-001-2.mp3"), t2);
        QCOMPARE(slurp(dir + "/cover.jpg"), cover);
        QVERIFY(QDir(dir).entryList({"*.part"}).isEmpty());
        // every request carried the Bearer header
        for (const auto &g : http->seen) QCOMPARE(g.auth, "Bearer " + kSecret);

        PlaybackSession s;
        s.bookId = id; s.sessionId = "sess"; s.startSec = 12;
        for (int k = 1; k <= 2; ++k) { AudioTrack t; t.index = k; t.url = QUrl("http://x/remote" + QString::number(k)); s.tracks.push_back(t); }
        const PlaybackSession o = m->resolveOffline(s);
        QCOMPARE(o.tracks.size(), 2);
        QVERIFY(o.tracks[0].url.isLocalFile());
        QCOMPARE(slurp(o.tracks[1].url.toLocalFile()), t2);
        QCOMPARE(o.sessionId, s.sessionId);
        QCOMPARE(o.startSec, 12.0);
        QVERIFY(o.coverUrl.isLocalFile());
        // unknown book / track count mismatch: unchanged
        PlaybackSession other = s; other.bookId = "nope";
        QVERIFY(!m->resolveOffline(other).tracks[0].url.isLocalFile());
        PlaybackSession three = s; three.tracks.push_back(AudioTrack{});
        QVERIFY(!m->resolveOffline(three).tracks[0].url.isLocalFile());
    }

    // pump() works from the queued books and a running count: a long queue drains two at a time, in order, and
    // cancelling a running book hands its slot on.
    void longQueueDrainsInOrderAndCancelFreesASlot()
    {
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->setMaxConcurrent(2);
        QStringList ids;
        for (int i = 0; i < 12; ++i) { ids << newBook(); m->enqueue(ids.last()); }
        QVERIFY(waitFor([&] { return m->info(ids[0]).state == DownloadInfo::Downloading || m->info(ids[0]).state == DownloadInfo::Done; }));
        int active = 0;
        for (const QString &id : ids) active += m->info(id).state == DownloadInfo::Downloading;
        QVERIFY(active <= 2);
        for (const QString &id : ids.mid(4)) QVERIFY(m->info(id).state != DownloadInfo::Done);   // later books wait their turn
        m->cancel(ids[1]);
        for (const QString &id : ids) if (id != ids[1]) QVERIFY(waitState(*m, id, DownloadInfo::Done, 60000));
        QVERIFY(!m->bookIds().contains(ids[1]));
    }

    void tokenNeverPersisted()
    {
        const QString id = newBook();
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        const QString idx = indexText();
        QVERIFY(!idx.isEmpty());
        QVERIFY(!idx.contains(QString::fromLatin1(kSecret)));
        QVERIFY(!idx.contains("token="));
        QVERIFY(!idx.contains("Bearer"));
        // failures do not leak it either
        const QString bad = newBook();
        route(bad, 1).status = 500;
        m->enqueue(bad);
        QVERIFY(waitState(*m, bad, DownloadInfo::Failed));
        QVERIFY(!m->info(bad).error.contains(QString::fromLatin1(kSecret)));
        QVERIFY(!indexText().contains(QString::fromLatin1(kSecret)));
    }

    void resumeAfterKill()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;   // ~1 MB/s
        qint64 partSize = 0;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(id);
            QVERIFY(waitFor([&] { return m->info(id).bytesDone > 80 * 1024; }));
        }   // destroyed mid-transfer: the "kill"; .part stays
        const QString part = root + "/books/" + id + "/track-000-1.mp3.part";
        partSize = QFileInfo(part).size();
        QVERIFY(partSize > 0 && partSize < t1.size());
        QVERIFY(!QFile::exists(root + "/books/" + id + "/track-000-1.mp3"));
        http->seen.clear();
        route(id, 1).bytesPerTick = 0;
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        // progress is known right after load, before any request
        QVERIFY(m2->info(id).bytesDone >= partSize);
        QCOMPARE(m2->info(id).state, DownloadInfo::Queued);
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));
        QCOMPARE(slurp(root + "/books/" + id + "/track-000-1.mp3"), t1);
        bool sawRange = false;
        for (const auto &g : http->seen)
            if (g.path.endsWith("t1.mp3")) { QCOMPARE(g.range, "bytes=" + QByteArray::number(partSize) + "-"); sawRange = true; }
        QVERIFY(sawRange);
    }

    void serverIgnoresRange()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(id);
            QVERIFY(waitFor([&] { return m->info(id).bytesDone > 60 * 1024; }));
        }
        route(id, 1).bytesPerTick = 0;
        route(id, 1).ignoreRange = true;
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));
        QCOMPARE(slurp(m2->bookDir(id) + "/track-000-1.mp3"), t1);   // not t1 with a duplicated head
    }

    void pauseAndResume()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitFor([&] { return m->info(id).bytesDone > 40 * 1024; }));
        m->pause(id);
        QCOMPARE(m->info(id).state, DownloadInfo::Paused);
        const qint64 at = m->info(id).bytesDone;
        QTest::qWait(150);
        QCOMPARE(m->info(id).bytesDone, at);   // really stopped
        route(id, 1).bytesPerTick = 0;
        m->resume(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QCOMPARE(slurp(m->bookDir(id) + "/track-000-1.mp3"), t1);
        QCOMPARE(slurp(m->bookDir(id) + "/track-001-2.mp3"), t2);
    }

    void holdStopsTransfersAndReleaseResumes()
    {
        const QString id = newBook(), other = newBook();
        route(id, 1).bytesPerTick = 4096;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitFor([&] { return m->info(id).bytesDone > 40 * 1024; }));
        QCOMPARE(m->info(id).state, DownloadInfo::Downloading);
        m->setHold(true);
        QCOMPARE(m->info(id).state, DownloadInfo::Queued);           // reads as waiting, not paused
        const qint64 at = m->info(id).bytesDone;
        m->enqueue(other);                                           // a new book does not start while held
        QTest::qWait(250);
        QCOMPARE(m->info(id).bytesDone, at);
        QCOMPARE(m->info(other).state, DownloadInfo::Queued);
        QCOMPARE(m->info(other).bytesDone, qint64(0));
        route(id, 1).bytesPerTick = 0;
        m->setHold(false);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));              // resumed from the .part file
        QVERIFY(waitState(*m, other, DownloadInfo::Done));
        QCOMPARE(slurp(m->bookDir(id) + "/track-000-1.mp3"), t1);
    }

    // Regression: the fixture server used to free its connection table before its child sockets were deleted, so a socket
    // still open at teardown wrote into freed memory (heap corruption in whichever test ran next; ASan: heap-use-after-free).
    void mockServerTeardownWithLiveConnections()
    {
        for (int round = 0; round < 20; ++round) {
            auto *srv = new MockHttp;
            srv->routes["/x"].body = MockHttp::pattern(2048, 5);
            QTcpSocket c1, c2;   // c1 has finished its request (keep-alive, idle); c2 only connected
            c1.connectToHost(QHostAddress::LocalHost, QUrl(srv->base()).port());
            QVERIFY(c1.waitForConnected(2000));
            c1.write("GET /x HTTP/1.1\r\nHost: x\r\n\r\n");
            QVERIFY(waitFor([&] { return c1.bytesAvailable() >= 2048; }, 3000));
            c2.connectToHost(QHostAddress::LocalHost, QUrl(srv->base()).port());
            QVERIFY(c2.waitForConnected(2000));
            QTest::qWait(10);
            delete srv;   // idle keep-alive and fresh sockets still open
            QTest::qWait(5);
        }
    }

    void cancelDeletesEverything()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;
        auto m = mgr();
        m->setMinFreeBytes(0);
        DownloadModel model(m.get());
        m->enqueue(id);
        QCOMPARE(model.rowCount(), 1);
        QVERIFY(waitFor([&] { return m->info(id).bytesDone > 40 * 1024; }));
        QSignalSpy rem(m.get(), &DownloadManager::bookRemoved);
        m->cancel(id);
        QCOMPARE(rem.count(), 1);
        QVERIFY(!QDir(root + "/books/" + id).exists());
        QVERIFY(!m->info(id).valid);
        QCOMPARE(model.rowCount(), 0);
        QVERIFY(!indexText().contains(id));
        const int n = http->count(("/" + id + "/t1.mp3").toLatin1());
        QTest::qWait(100);
        QCOMPARE(http->count(("/" + id + "/t1.mp3").toLatin1()), n);   // no retry loop
        // removing a finished book works too
        const QString id2 = newBook();
        m->enqueue(id2);
        QVERIFY(waitState(*m, id2, DownloadInfo::Done));
        m->remove(id2);
        QVERIFY(!QDir(root + "/books/" + id2).exists());
    }

    void shortFileKeepsPartAndRetryResumes()
    {
        const QString id = newBook();
        route(id, 1).dropAfter = 100 * 1024;   // connection dies early
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->setRetryTiming(10, 10, 0);          // give up on the first drop: stalled, not failed
        m->enqueue(id);
        QVERIFY2(waitFor([&] { return m->info(id).state == DownloadInfo::Queued && m->info(id).error.contains("network"); }), qPrintable(QString::number(m->info(id).state) + " " + m->info(id).error));
        QVERIFY(!QFile::exists(m->bookDir(id) + "/track-000-1.mp3"));   // never finalized
        const qint64 part = QFileInfo(m->bookDir(id) + "/track-000-1.mp3.part").size();
        QVERIFY(part > 0 && part < t1.size());
        route(id, 1).dropAfter = -1;
        http->seen.clear();
        QTest::qWait(200);
        QCOMPARE(http->seen.size(), 0);          // stalled: nothing is retried by itself any more
        m->retryNow();                           // the network is back
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QCOMPARE(slurp(m->bookDir(id) + "/track-000-1.mp3"), t1);
        QCOMPARE(http->seen.first().range, "bytes=" + QByteArray::number(part) + "-");
    }

    void networkLossRetriesWithBackoffAndResumes()
    {
        const QString id = newBook();
        route(id, 2).dropAfter = 50 * 1024;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->setRetryTiming(40, 200, 60000);
        QSignalSpy failed(m.get(), &DownloadManager::failed);
        m->enqueue(id);
        // track 1 completes, track 2 is cut: the book backs off (Queued, a reason) and tries again by itself
        QVERIFY(waitFor([&] { return route(id, 2).body.size() > 0 && http->count(("/" + id + "/t2.mp3").toLatin1()) >= 3; }));
        QVERIFY(m->info(id).state != DownloadInfo::Failed);
        QCOMPARE(failed.count(), 0);
        QVERIFY(m->info(id).state == DownloadInfo::Queued || m->info(id).state == DownloadInfo::Downloading);
        route(id, 2).dropAfter = -1;               // the network is back
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QCOMPARE(slurp(m->bookDir(id) + "/track-001-2.mp3"), t2);
        QCOMPARE(slurp(m->bookDir(id) + "/track-000-1.mp3"), t1);
        QCOMPARE(failed.count(), 0);
        // every retry after the first cut asked for the rest, never the whole file again
        int ranged = 0;
        for (const auto &g : http->seen) ranged += g.path.endsWith("t2.mp3") && g.range.startsWith("bytes=") && !g.range.startsWith("bytes=0-");
        QVERIFY(ranged >= 1);
    }

    void serverErrorsAreTransientButNotFoundFails()
    {
        const QString id = newBook();
        route(id, 1).status = 503;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->setRetryTiming(30, 60, 60000);
        m->enqueue(id);
        QVERIFY(waitFor([&] { return http->count(("/" + id + "/t1.mp3").toLatin1()) >= 3; }));
        QVERIFY(m->info(id).state != DownloadInfo::Failed);
        route(id, 1).status = 0;
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        const QString id2 = newBook();
        route(id2, 1).status = 404;
        m->enqueue(id2);
        QVERIFY(waitState(*m, id2, DownloadInfo::Failed));
    }

    void restartWaitsForTheSignInBeforeResuming()
    {
        const QString id = newBook();
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            src->failPlans = false;
            route(id, 1).bytesPerTick = 1024;
            m->enqueue(id);
            QVERIFY(waitFor([&] { return m->info(id).bytesDone > 20 * 1024; }));
        }                                                    // the process dies mid-download
        route(id, 1).bytesPerTick = 0;
        src->setReady(false);                                // restart: the token is not restored yet
        http->seen.clear();
        src->asked.clear();
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QTest::qWait(300);
        QCOMPARE(http->seen.size(), 0);                      // nothing asked of the server without credentials
        QVERIFY(m2->info(id).state != DownloadInfo::Failed);
        src->setReady(true);                                 // sign-in restored
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));
        QCOMPARE(slurp(m2->bookDir(id) + "/track-000-1.mp3"), t1);
        QVERIFY(http->seen.first().range.startsWith("bytes="));   // resumed with a Range, not from zero
    }

    void chaptersAreStoredAtDownloadTime()
    {
        const QString id = newBook();
        DownloadPlan p = src->plans[id];
        for (int i = 0; i < 3; ++i) { Chapter c; c.index = i; c.title = "Ch " + QString::number(i + 1); c.startSec = i * 60.0; c.endSec = (i + 1) * 60.0; p.chapters.push_back(c); }
        src->plans[id] = p;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QVERIFY(QFile::exists(m->bookDir(id) + "/chapters.json"));
        const PlaybackSession s = m->offlineSession(id);     // no server involved
        QCOMPARE(s.chapters.size(), 3);
        QCOMPARE(s.chapters[1].title, QString("Ch 2"));
        QCOMPARE(s.chapters[2].startSec, 120.0);
        // a second manager (a restart) still has them
        auto m2 = mgr();
        QCOMPARE(m2->offlineSession(id).chapters.size(), 3);
    }

    void storageBytesReadsTheVolume()
    {
        const StorageBytes sb = storageBytes(tmp.path() + "/does/not/exist/yet");   // nearest existing parent
        QVERIFY(sb.free > 0);
        QVERIFY(sb.total >= sb.free);
        const QString id = newBook();
        auto m = mgr();
        m->setMinFreeBytes(qint64(1) << 60);   // more headroom than any disk has
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Failed));
        QVERIFY(m->info(id).error.contains("Not enough storage"));
        QVERIFY(m->info(id).error.contains("free"));
    }

    void serverSizeMismatchIsDetected()
    {
        // The server advertises (via the plan) more bytes than the file really has, and the body is
        // complete from HTTP's point of view: must be reported as short, not finalized.
        const QString id = newBook();
        src->plans[id].tracks[0].sizeBytes = t1.size() + 5000;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Failed));
        QVERIFY2(m->info(id).error.contains("Incomplete") || m->info(id).error.contains("range", Qt::CaseInsensitive), qPrintable(m->info(id).error));
        QVERIFY(!QFile::exists(m->bookDir(id) + "/track-000-1.mp3"));
        QVERIFY(!m->isDownloaded(id));
    }

    void corruptLongFileIsRejected()
    {
        const QString id = newBook();
        src->plans[id].tracks[0].sizeBytes = t1.size() - 1000;   // server sends more than reported
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Failed));
        QVERIFY(m->info(id).error.contains("Corrupt"));
        QVERIFY(!QFile::exists(m->bookDir(id) + "/track-000-1.mp3"));
        QVERIFY(!QFile::exists(m->bookDir(id) + "/track-000-1.mp3.part"));
    }

    void damagedFinishedBookDetectedAtStartupAndByVerify()
    {
        const QString id = newBook();
        QString file;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(id);
            QVERIFY(waitState(*m, id, DownloadInfo::Done));
            file = m->bookDir(id) + "/track-001-2.mp3";
            QVERIFY(m->verify(id));
        }
        {   // truncate a finished file behind our back
            QFile f(file);
            QVERIFY(f.open(QIODevice::ReadWrite));
            f.resize(1000);
        }
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QCOMPARE(m2->info(id).state, DownloadInfo::Failed);
        QVERIFY(!m2->isDownloaded(id));
        PlaybackSession s; s.bookId = id; AudioTrack a, b; a.index = 1; b.index = 2; s.tracks = {a, b};
        QVERIFY(!m2->resolveOffline(s).tracks[0].url.isLocalFile());
        // retry repairs it by re-fetching just the damaged track
        http->seen.clear();
        m2->resume(id);
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));
        QCOMPARE(slurp(file), t2);
        QCOMPARE(http->count(("/" + id + "/t1.mp3").toLatin1()), 0);
        // verify() on a live manager catches a deleted file
        QFile::remove(file);
        QVERIFY(!m2->verify(id));
        QCOMPARE(m2->info(id).state, DownloadInfo::Failed);
    }

    void lowDiskRefusesBeforeAnyRequest()
    {
        const QString id = newBook();
        auto m = mgr();
        m->setFreeSpaceProvider([](const QString &) { return qint64(1024 * 1024); });   // 1 MB free
        m->setMinFreeBytes(0);
        // book needs ~500 KB: fits
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        // headroom makes the same book not fit
        const QString id2 = newBook();
        m->setMinFreeBytes(900 * 1024);
        http->seen.clear();
        m->enqueue(id2);
        QVERIFY(waitState(*m, id2, DownloadInfo::Failed));
        QVERIFY(m->info(id2).error.contains("Not enough storage"));
        QCOMPARE(http->seen.size(), 0);
        QVERIFY(!QFile::exists(m->bookDir(id2) + "/track-000-1.mp3.part"));
        // freeing space then retrying works
        m->setFreeSpaceProvider([](const QString &) { return qint64(10) * 1024 * 1024 * 1024; });
        m->resume(id2);
        QVERIFY(waitState(*m, id2, DownloadInfo::Done));
    }

    void releaseAllStopsTransfersKeepsFilesAndReloadRestores()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitFor([&] { return m->info(id).bytesDone > 20 * 1024; }));
        m->releaseAll();
        QVERIFY(!m->info(id).valid);
        QVERIFY(!m->hasWork());
        QVERIFY(QFileInfo::exists(m->bookDir(id)));                 // files are the caller's to move, not deleted
        const int seenNow = http->seen.size();
        QTest::qWait(300);
        QCOMPARE(http->seen.size(), seenNow);                       // nothing is fetched any more
        route(id, 1).bytesPerTick = 0;
        m->reload();
        QVERIFY(m->info(id).valid);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
    }

    void resumeSendsIfRangeAndRestartsWhenTheFileChanged()
    {
        const QString id = newBook();
        route(id, 1).etag = "\"v1\"";
        route(id, 1).bytesPerTick = 4096;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(id);
            QVERIFY(waitFor([&] { return m->info(id).bytesDone > 60 * 1024; }));
        }
        // the same size, other bytes, other ETag
        QByteArray other = t1;
        for (char &c : other) c = char(c ^ 0x5a);
        route(id, 1).body = other;
        route(id, 1).etag = "\"v2\"";
        route(id, 1).bytesPerTick = 0;
        http->seen.clear();
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));
        bool sentIfRange = false;
        for (const SeenGet &g : std::as_const(http->seen))
            if (g.path.endsWith("t1.mp3") && !g.range.isEmpty()) sentIfRange |= g.ifRange == "\"v1\"";
        QVERIFY(sentIfRange);
        QCOMPARE(slurp(m2->bookDir(id) + "/track-000-1.mp3"), other);   // not a stitch of two files
    }

    void concurrentBooksReserveEachOthersSpace()
    {
        const QString a = newBook(), b = newBook();
        auto m = mgr();
        m->setMinFreeBytes(0);
        route(a, 1).bytesPerTick = 1024;
        const qint64 one = t1.size() + t2.size();
        m->setFreeSpaceProvider([one](const QString &) { return one + one / 2; });   // room for one and a half books
        m->enqueue(a);
        QVERIFY(waitFor([&] { return m->info(a).state == DownloadInfo::Downloading; }));
        m->enqueue(b);
        QVERIFY(waitState(*m, b, DownloadInfo::Failed));
        QVERIFY(m->info(b).error.contains("Not enough storage"));
    }

    void restartPersistence()
    {
        const QString done = newBook(), paused = newBook(), failedId = newBook();
        route(paused, 1).bytesPerTick = 4096;
        route(failedId, 1).status = 404;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(done);
            QVERIFY(waitState(*m, done, DownloadInfo::Done));
            m->enqueue(paused);
            QVERIFY(waitFor([&] { return m->info(paused).bytesDone > 30 * 1024; }));
            m->pause(paused);
            m->enqueue(failedId);
            QVERIFY(waitState(*m, failedId, DownloadInfo::Failed));
        }
        const QJsonObject idx = QJsonDocument::fromJson(slurp(root + "/index.json")).object();
        QCOMPARE(idx["version"].toInt(), DownloadManager::kIndexVersion);

        src->asked.clear();
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QCOMPARE(m2->bookIds(), (QStringList{done, paused, failedId}));
        QCOMPARE(m2->info(done).state, DownloadInfo::Done);
        QCOMPARE(m2->info(done).title, QString("Title " + done));
        QCOMPARE(m2->info(paused).state, DownloadInfo::Paused);
        QVERIFY(m2->info(paused).bytesDone > 0);
        QVERIFY(m2->info(paused).progress > 0 && m2->info(paused).progress < 1);
        QCOMPARE(m2->info(failedId).state, DownloadInfo::Failed);
        QVERIFY(m2->info(failedId).error.contains("404"));
        QTest::qWait(100);
        QVERIFY(src->asked.isEmpty());          // nothing re-planned, paused stays paused
        QCOMPARE(m2->info(paused).state, DownloadInfo::Paused);
        route(paused, 1).bytesPerTick = 0;
        m2->resume(paused);
        QVERIFY(waitState(*m2, paused, DownloadInfo::Done));
        QCOMPARE(slurp(m2->bookDir(paused) + "/track-000-1.mp3"), t1);
    }

    void queuedBooksResumeAutomatically()
    {
        const QString id = newBook();
        route(id, 1).bytesPerTick = 4096;
        {
            auto m = mgr();
            m->setMinFreeBytes(0);
            m->enqueue(id);
            QVERIFY(waitFor([&] { return m->info(id).bytesDone > 20 * 1024; }));
        }
        route(id, 1).bytesPerTick = 0;
        auto m2 = mgr();
        m2->setMinFreeBytes(0);
        QVERIFY(waitState(*m2, id, DownloadInfo::Done));   // no explicit resume call
    }

    void futureOrCorruptIndexIsKeptAside()
    {
        QDir().mkpath(root);
        QFile f(root + "/index.json");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(R"({"version":99,"books":[{"id":"x"}]})");
        f.close();
        auto m = mgr();
        QVERIFY(m->bookIds().isEmpty());
        QVERIFY(!QDir(root).entryList({"index.json.unreadable-*"}).isEmpty());   // preserved, not overwritten
    }

    void concurrencyIsBounded()
    {
        QStringList ids;
        for (int i = 0; i < 4; ++i) { ids << newBook(); route(ids.last(), 1).bytesPerTick = 8192; route(ids.last(), 2).bytesPerTick = 8192; }
        auto m = mgr();
        m->setMinFreeBytes(0);
        int peak = 0;
        connect(m.get(), &DownloadManager::bookChanged, this, [&] {
            int n = 0;
            for (const QString &i : ids) n += m->info(i).state == DownloadInfo::Downloading;
            peak = qMax(peak, n);
        });
        for (const QString &i : ids) m->enqueue(i);
        QVERIFY(waitFor([&] { for (const QString &i : ids) if (m->info(i).state != DownloadInfo::Done) return false; return true; }, 30000));
        QCOMPARE(peak, 2);
    }

    void failedPlanAndAuthFailure()
    {
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue("unknown");
        QVERIFY(waitState(*m, "unknown", DownloadInfo::Failed));
        const QString id = newBook();
        http->requiredToken = "different";
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Failed));
        QVERIFY(m->info(id).error.contains("401"));
    }

    void expiredTokenOnThePlanRefreshesOnceAndAsksAgain()
    {
        const QString id = newBook();
        auto m = mgr();
        m->setMinFreeBytes(0);
        int refreshes = 0;
        m->setAuthRetry([&](std::function<void(bool)> done) { ++refreshes; done(true); });
        src->authFailPlans = 1;
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QCOMPARE(refreshes, 1);
        QVERIFY(src->asked.count(id) >= 2);   // the first ask, the one after the refresh (and the start-up resumeAll may add one)
    }

    void refusedRefreshFailsThePlanWithTheAuthError()
    {
        const QString id = newBook();
        auto m = mgr();
        m->setMinFreeBytes(0);
        int refreshes = 0;
        m->setAuthRetry([&](std::function<void(bool)> done) { ++refreshes; done(false); });
        src->authFailPlans = 5;
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Failed));
        QVERIFY(m->info(id).error.contains("401"));
        QCOMPARE(refreshes, 1);   // one refresh per book, not a loop
    }

    void missingCoverIsNotFatal()
    {
        const QString id = newBook();
        http->routes.remove(("/" + id + "/cover").toLatin1());
        auto m = mgr();
        m->setMinFreeBytes(0);
        m->enqueue(id);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        QVERIFY(m->localCoverUrl(id).isEmpty());
    }

    void modelRolesAndInvokables()
    {
        const QString id = newBook();
        auto m = mgr();
        m->setMinFreeBytes(0);
        DownloadModel model(m.get());
        QSignalSpy ins(&model, &QAbstractItemModel::rowsInserted);
        model.enqueue(id);
        QCOMPARE(ins.count(), 1);
        const auto roles = model.roleNames().values();
        for (const char *r : {"bookId", "title", "author", "state", "progress", "bytesDone", "bytesTotal", "error"})
            QVERIFY2(roles.contains(r), r);
        QVERIFY(waitState(*m, id, DownloadInfo::Done));
        const QModelIndex ix = model.index(0);
        QCOMPARE(model.data(ix, DownloadModel::BookIdRole).toString(), id);
        QCOMPARE(model.data(ix, DownloadModel::StateRole).toString(), QString("done"));
        QCOMPARE(model.data(ix, DownloadModel::ProgressRole).toDouble(), 1.0);
        QCOMPARE(model.data(ix, DownloadModel::BytesTotalRole).toLongLong(), qint64(t1.size() + t2.size()));
        QCOMPARE(model.data(ix, DownloadModel::TitleRole).toString(), QString("Title " + id));
        QVERIFY(model.isDownloaded(id));
    }

    void absItemSourceParsesItem()
    {
        const QByteArray js = R"({"id":"abc","media":{"metadata":{"title":"T","authorName":"A","narratorName":"N"},
          "tracks":[{"index":1,"ino":"11","startOffset":0,"duration":10.5,"mimeType":"audio/mp4","metadata":{"filename":"a.m4b","size":1234}},
                    {"index":2,"ino":"22","startOffset":10.5,"duration":5,"metadata":{"filename":"b.m4b","size":99}}]}})";
        QString err;
        const DownloadPlan p = AbsItemSource::parseItem(QJsonDocument::fromJson(js).object(), QUrl("https://h.example/abs"), &err);
        QCOMPARE(p.tracks.size(), 2);
        QCOMPARE(p.title, QString("T"));
        QCOMPARE(p.tracks[0].sizeBytes, qint64(1234));
        QCOMPARE(p.tracks[1].track.startOffsetSec, 10.5);
        QCOMPARE(p.tracks[0].track.url.toString(), QString("https://h.example/abs/api/items/abc/file/11"));
        QVERIFY(!p.tracks[0].track.url.hasQuery());
        QVERIFY(!p.coverUrl.hasQuery());
        QVERIFY(AbsItemSource::parseItem(QJsonDocument::fromJson("{\"id\":\"x\",\"media\":{}}").object(), QUrl("https://h"), &err).tracks.isEmpty());
        QVERIFY(!err.isEmpty());
    }

    // ---- ebooks: the epub of an item downloads under its own key, next to the item's audio
    void ebookItemParses()
    {
        const QByteArray js = R"({"id":"e1","media":{"metadata":{"title":"T","authorName":"A"},"ebookFormat":"epub",
          "ebookFile":{"ino":"77","metadata":{"filename":"x.epub","ext":".epub","size":4321}}}})";
        QString err;
        const DownloadPlan p = AbsItemSource::parseEbookItem(QJsonDocument::fromJson(js).object(), QUrl("https://h.example/abs"), &err);
        QCOMPARE(p.bookId, ebookKey("e1"));
        QCOMPARE(p.tracks.size(), 1);
        QCOMPARE(p.tracks[0].sizeBytes, qint64(4321));
        QCOMPARE(p.tracks[0].track.url.toString(), QString("https://h.example/abs/api/items/e1/ebook"));
        QVERIFY(!p.tracks[0].track.url.hasQuery());
        QCOMPARE(ebookItemId(p.bookId), QString("e1"));
        // a PDF is not downloadable, an item without an ebook neither
        const QByteArray pdf = R"({"id":"e2","media":{"ebookFile":{"metadata":{"ext":".pdf","size":9}}}})";
        QVERIFY(AbsItemSource::parseEbookItem(QJsonDocument::fromJson(pdf).object(), QUrl("https://h"), &err).tracks.isEmpty());
        QVERIFY(err.contains("EPUB"));
        QVERIFY(AbsItemSource::parseEbookItem(QJsonDocument::fromJson("{\"id\":\"x\",\"media\":{}}").object(), QUrl("https://h"), &err).tracks.isEmpty());
    }
    void ebookDownloadsAndIsFoundByItemId()
    {
        const QByteArray epub = MockHttp::pattern(50 * 1024, 7);
        const QString item = "item" + QString::number(++seq), key = ebookKey(item);
        http->routes[("/" + item + "/ebook").toLatin1()].body = epub;
        http->routes[("/" + item + "/cover").toLatin1()].body = cover;
        DownloadPlan p;
        p.bookId = key; p.title = "Ebook T"; p.author = "Ebook A";
        p.coverUrl = QUrl(http->base() + "/" + item + "/cover");
        PlanTrack t;
        t.track.index = 1;
        t.track.url = QUrl(http->base() + "/" + item + "/ebook");
        t.sizeBytes = epub.size();
        t.fileName = "whatever name.epub";
        p.tracks.push_back(t);
        src->plans[key] = p;
        auto m = mgr();
        m->setMinFreeBytes(0);
        QVERIFY(m->ebookPath(item).isEmpty());
        m->enqueue(key);
        QVERIFY(waitState(*m, key, DownloadInfo::Done));
        const QString path = m->ebookPath(item);
        QVERIFY(!path.isEmpty());
        QVERIFY(path.endsWith(".epub"));
        QCOMPARE(slurp(path), epub);
        for (const auto &g : http->seen) QCOMPARE(g.auth, "Bearer " + kSecret);
        // the item's audio has its own key and is not affected
        QVERIFY(!m->isDownloaded(item));
        QVERIFY(m->offlineSession(item).bookId.isEmpty());
        // survives a restart
        auto again = mgr();
        QCOMPARE(again->ebookPath(item), path);
        // a damaged file is not served
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate)); f.write("short"); f.close();
        QVERIFY(again->ebookPath(item).isEmpty());
        // removing deletes the file
        again->remove(key);
        QVERIFY(again->ebookPath(item).isEmpty());
        QVERIFY(!QFileInfo::exists(path));
    }
};

QTEST_MAIN(TstManager)
#include "tst_manager.moc"
