// SPDX-License-Identifier: MIT
// Live smoke test against a real server. Skipped unless ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE are set.
// The token file holds only the API token; it is read into memory and never printed.
#include "abs_client.h"
#include "bookmark_model.h"
#include <QFile>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

class TstLive : public QObject {
    Q_OBJECT
    AbsClient *c = nullptr;
    QSet<QString> baseline;   // books that had progress before the test; anything else is residue we delete
    QHash<QString, BookProgress> fetchProgress()
    {
        QSignalSpy me(c, &AbsClient::progressReady);
        c->fetchMe();
        if (!me.wait(15000))
            return {};
        return me.first().at(0).value<QHash<QString, BookProgress>>();
    }
private slots:
    void initTestCase()
    {
        const QString url = qEnvironmentVariable("ABP_LIVE_URL");
        const QString tf = qEnvironmentVariable("ABP_LIVE_TOKEN_FILE");
        if (url.isEmpty() || tf.isEmpty())
            QSKIP("set ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE to run");
        QFile f(tf);
        QVERIFY2(f.open(QIODevice::ReadOnly), "cannot read token file");
        c = new AbsClient(this);
        c->setServerUrl(QUrl(url));
        c->setToken(QString::fromUtf8(f.readAll()).trimmed());
        const auto before = fetchProgress();
        for (auto it = before.cbegin(); it != before.cend(); ++it)
            baseline.insert(it.key());
    }
    void cleanupTestCase()
    {
        if (!c)
            return;
        // Remove the progress entries our sessions created (not ones that existed before).
        const auto now = fetchProgress();
        for (auto it = now.cbegin(); it != now.cend(); ++it) {
            if (baseline.contains(it.key()))
                continue;
            QSignalSpy done(c, &AbsClient::progressReset);
            c->resetProgress(it.key());
            QVERIFY(done.wait(15000));
        }
        const auto after = fetchProgress();
        for (auto it = after.cbegin(); it != after.cend(); ++it)
            QVERIFY2(baseline.contains(it.key()), "progress residue left on the server");
    }
    void pingAndLibraries()
    {
        QSignalSpy ping(c, &AbsClient::pingFinished);
        c->ping();
        QVERIFY(ping.wait(15000));
        QVERIFY(ping.first().at(0).toBool());
        QSignalSpy libs(c, &AbsClient::librariesReady);
        QSignalSpy fail(c, &AbsClient::requestFailed);
        c->fetchLibraries();
        QTRY_VERIFY_WITH_TIMEOUT(libs.count() + fail.count() > 0, 15000);
        QCOMPARE(fail.count(), 0);
        QVERIFY(!libs.first().at(0).value<QVector<LibraryInfo>>().isEmpty());
    }
    void firstBookSessionRoundTrip()
    {
        QSignalSpy libs(c, &AbsClient::librariesReady);
        c->fetchLibraries();
        QVERIFY(libs.wait(15000));
        QString lib;
        for (const auto &l : libs.first().at(0).value<QVector<LibraryInfo>>())
            if (l.mediaType == "book") { lib = l.id; break; }
        QVERIFY(!lib.isEmpty());
        QSignalSpy items(c, &AbsClient::itemsReady);
        c->fetchItems(lib);
        QVERIFY(items.wait(30000));
        const auto books = items.first().at(1).value<QVector<BookSummary>>();
        QVERIFY(!books.isEmpty());
        QSignalSpy det(c, &AbsClient::itemDetailReady);
        c->fetchItemDetail(books.first().bookId);
        QVERIFY(det.wait(15000));
        QVERIFY(!det.first().at(0).value<BookDetail>().tracks.isEmpty());
        // Opening a session and closing it with zero listened time must not change progress.
        QSignalSpy st(c, &IPlaybackBackend::sessionStarted);
        c->startSession(books.first().bookId);
        QVERIFY(st.wait(20000));
        const auto s = st.first().at(0).value<PlaybackSession>();
        QSignalSpy closed(c, &AbsClient::sessionClosed);
        c->closeSession(s.sessionId, s.startSec, 0);
        QVERIFY(closed.wait(15000));
    }
    // Full scripted session: items, detail, cover, session, real audio bytes, two syncs, close, bookmarks. Cleans up after itself.
    void scriptedSession()
    {
        QSignalSpy libs(c, &AbsClient::librariesReady);
        c->fetchLibraries();
        QVERIFY(libs.wait(15000));
        QString lib;
        for (const auto &l : libs.first().at(0).value<QVector<LibraryInfo>>())
            if (l.mediaType == "book") { lib = l.id; break; }
        QSignalSpy items(c, &AbsClient::itemsReady);
        c->fetchItems(lib);
        QVERIFY(items.wait(30000));
        const auto books = items.first().at(1).value<QVector<BookSummary>>();
        QVERIFY(books.size() > 10);
        QVERIFY(!books.first().title.isEmpty());
        const QString id = books.first().bookId;

        QSignalSpy det(c, &AbsClient::itemDetailReady);
        c->fetchItemDetail(id);
        QVERIFY(det.wait(15000));
        const auto d = det.first().at(0).value<BookDetail>();
        QVERIFY(!d.chapters.isEmpty());
        QVERIFY(!d.tracks.isEmpty());
        QVERIFY(d.tracks.first().durationSec > 0);

        QSignalSpy cov(c, &AbsClient::coverFetched);
        c->fetchCover(id, 120);
        QVERIFY(cov.wait(15000));
        QVERIFY(cov.first().at(2).toByteArray().size() > 100);
        QVERIFY(cov.first().at(3).toString().startsWith("image/"));

        QSignalSpy st(c, &IPlaybackBackend::sessionStarted);
        c->startSession(id);
        QVERIFY(st.wait(20000));
        const auto s = st.first().at(0).value<PlaybackSession>();
        QVERIFY(!s.tracks.isEmpty());
        // Range-fetch 4 KB of the first track with the resolved URL (token as ?token=; no header sent).
        QNetworkAccessManager nam;
        QNetworkRequest req(s.tracks.first().url);
        req.setRawHeader("Range", "bytes=0-4095");
        QNetworkReply *rep = nam.get(req);
        QSignalSpy fin(rep, &QNetworkReply::finished);
        QVERIFY(fin.wait(20000));
        QCOMPARE(rep->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), 206);
        QCOMPARE(rep->readAll().size(), 4096);
        rep->deleteLater();

        for (int i = 0; i < 2; ++i) {
            QSignalSpy sy(c, &AbsClient::sessionSynced);
            c->syncSession(s.sessionId, s.startSec, 0);
            QVERIFY(sy.wait(15000));
        }
        QSignalSpy closed(c, &AbsClient::sessionClosed);
        c->closeSession(s.sessionId, s.startSec, 0);
        QVERIFY(closed.wait(15000));

        // Bookmarks round trip on that book, removed again.
        BookmarkModel bm(c);
        bm.setBookId(id);
        QTRY_VERIFY_WITH_TIMEOUT(c->bookmarksFor(id).size() >= 0 && bm.rowCount() >= 0, 100);
        QTest::qWait(1500);                      // let the initial reload settle
        const int n0 = c->bookmarksFor(id).size();
        c->createBookmark(id, 7, "abp live test");
        QTRY_COMPARE_WITH_TIMEOUT(c->bookmarksFor(id).size(), n0 + 1, 15000);
        c->deleteBookmark(id, 7);
        QTRY_COMPARE_WITH_TIMEOUT(c->bookmarksFor(id).size(), n0, 15000);
        c->fetchBookmarks(id);                   // confirm against the server, not the local cache
        QTest::qWait(1500);
        QCOMPARE(c->bookmarksFor(id).size(), n0);
    }
};
QTEST_MAIN(TstLive)
#include "tst_live.moc"
