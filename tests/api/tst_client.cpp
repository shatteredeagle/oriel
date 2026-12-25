// SPDX-License-Identifier: MIT
#include "abs_client.h"
#include "mock_server.h"
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

// Collects every Qt log line so tests can prove the token is never logged.
static QStringList g_log;
static void capture(QtMsgType, const QMessageLogContext &, const QString &msg) { g_log << msg; }

class TstClient : public QObject {
    Q_OBJECT
    MockAbs *srv = nullptr;
    AbsClient *c = nullptr;
    QString token() const { return QString::fromLatin1(MockAbs::kToken); }
    void authed() { c->setToken(token()); }

private slots:
    void initTestCase() { qInstallMessageHandler(capture); }
    void init()
    {
        srv = new MockAbs(this);
        c = new AbsClient(this);
        c->setServerUrl(srv->url());
    }
    void cleanup() { delete c; delete srv; }
    void cleanupTestCase()
    {
        for (const QString &l : g_log)
            QVERIFY2(!l.contains(token()), "token appeared in a log line");
    }

    void pingOk()
    {
        QSignalSpy sp(c, &AbsClient::pingFinished);
        c->ping();
        QVERIFY(sp.wait());
        QCOMPARE(sp.first().at(0).toBool(), true);
        QVERIFY(!srv->last().headers.contains("authorization"));
    }
    void pingNotAbs()
    {
        srv->forceStatus = 404;
        QSignalSpy sp(c, &AbsClient::pingFinished);
        c->ping();
        QVERIFY(sp.wait());
        QCOMPARE(sp.first().at(0).toBool(), false);
    }
    void serverUnreachable()
    {
        AbsClient dead;
        dead.setServerUrl(QUrl("http://127.0.0.1:1"));
        QSignalSpy sp(&dead, &AbsClient::pingFinished);
        dead.ping();
        QVERIFY(sp.wait());
        QCOMPARE(sp.first().at(0).toBool(), false);
        QVERIFY(!sp.first().at(1).toString().isEmpty());
    }
    void loginToANonAudiobookshelfAddressSaysSo()
    {
        srv->forceStatus = 404;
        QSignalSpy bad(c, &AbsClient::loginFailed);
        c->login("alice", "x");
        QTRY_COMPARE(bad.count(), 1);
        QCOMPARE(bad.first().at(0).toString(), QString("No Audiobookshelf server answered at this address."));
    }
    void connectionFailuresHaveTheirOwnSentences()
    {
        AbsClient dead;
        dead.setServerUrl(QUrl("http://127.0.0.1:1"));
        QSignalSpy refused(&dead, &AbsClient::loginFailed);
        dead.login("a", "b");
        QTRY_COMPARE(refused.count(), 1);
        QVERIFY2(refused.first().at(0).toString().contains("refused the connection"), qPrintable(refused.first().at(0).toString()));
    }
    void schemeDefaultsToHttps()
    {
        AbsClient x;
        x.setServerUrl(QUrl("books.example.com/abs/"));
        QCOMPARE(x.serverUrl().toString(), QString("https://books.example.com/abs"));
    }

    void loginOk()
    {
        QSignalSpy ok(c, &AbsClient::loginSucceeded);
        c->login("alice", MockAbs::kPassword);
        QVERIFY(ok.wait());
        QCOMPARE(ok.first().at(0).toString(), token());
        QCOMPARE(ok.first().at(1).toString(), QString("alice"));
        QVERIFY(c->hasToken());
        const auto r = srv->last();
        QCOMPARE(r.path, QByteArray("/login"));
        QCOMPARE(r.json().value("username").toString(), QString("alice"));
        QVERIFY(!r.headers.contains("authorization"));
    }
    void loginWrongPassword()
    {
        QSignalSpy bad(c, &AbsClient::loginFailed);
        QSignalSpy ok(c, &AbsClient::loginSucceeded);
        c->login("alice", "nope");
        QVERIFY(bad.wait());
        QCOMPARE(ok.count(), 0);
        QVERIFY(!c->hasToken());
        QVERIFY(bad.first().at(0).toString().contains("password", Qt::CaseInsensitive));
    }
    void loginServerError()
    {
        srv->forceStatus = 500;
        srv->htmlOnError = true;
        QSignalSpy bad(c, &AbsClient::loginFailed);
        c->login("alice", "x");
        QVERIFY(bad.wait());
        QCOMPARE(bad.first().at(0).toString(), QString("The server answered with an error (HTTP 500). Try again in a moment."));   // html is not shown to users
    }

    void bearerHeaderSentAndUnauthorizedReported()
    {
        // no token set: server answers 401, client flags authFailed
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->fetchLibraries();
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(0).toString(), QString("libraries"));
        QCOMPARE(f.first().at(2).toBool(), true);
    }
    void libraries()
    {
        authed();
        QSignalSpy sp(c, &AbsClient::librariesReady);
        c->fetchLibraries();
        QVERIFY(sp.wait());
        const auto libs = sp.first().at(0).value<QVector<LibraryInfo>>();
        QCOMPARE(libs.size(), 2);
        QCOMPARE(libs[0].name, QString("Audiobooks"));
        QCOMPARE(libs[0].mediaType, QString("book"));
        QCOMPARE(libs[1].mediaType, QString("podcast"));
    }
    void itemsWithProgress()
    {
        authed();
        QSignalSpy sp(c, &AbsClient::itemsReady);
        c->fetchItems("lib");
        QVERIFY(sp.wait());
        const auto books = sp.first().at(1).value<QVector<BookSummary>>();
        QCOMPARE(books.size(), 67);
        const BookSummary &b = books[0];
        QVERIFY(!b.bookId.isEmpty() && !b.title.isEmpty() && b.durationSec > 0 && b.addedAt > 0);
        QVERIFY(b.coverUrl.toString().contains("/api/items/" + b.bookId + "/cover?token="));
        int inProg = 0, fin = 0;
        for (const auto &x : books) {
            inProg += x.progress > 0 && !x.isFinished;
            fin += x.isFinished;
        }
        QCOMPARE(inProg, 1);
        QCOMPARE(fin, 1);
        // me is fetched first, then items, both authenticated
        QCOMPARE(srv->count("GET", "/api/me"), 1);
        QCOMPARE(srv->count("GET", "/api/libraries/lib/items"), 1);
        QVERIFY(srv->last().path.contains("limit=0"));
        // the minified listing carries everything BookSummary reads (id, addedAt, duration, metadata names, numAudioFiles, ebookFormat)
        QVERIFY(srv->last().path.contains("minified=1"));
    }
    void itemsAuthFailure()
    {
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->fetchItems("lib");
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(0).toString(), QString("items"));
        QCOMPARE(f.first().at(2).toBool(), true);
    }
    void itemDetail()
    {
        authed();
        QSignalSpy sp(c, &AbsClient::itemDetailReady);
        c->fetchItemDetail("li_fixture_threefile");
        QVERIFY(sp.wait());
        const BookDetail d = sp.first().at(0).value<BookDetail>();
        QCOMPARE(d.summary.title, QString("The Fixture Book"));
        QCOMPARE(d.summary.series, QString("Test Series #2"));
        QCOMPARE(d.chapters.size(), 3);
        QCOMPARE(d.chapters[1].title, QString("Chapter 1"));
        QCOMPARE(d.chapters[1].startSec, 1800.0);
        QCOMPARE(d.tracks.size(), 3);
        QCOMPARE(d.tracks[1].startOffsetSec, 3600.5);
        QCOMPARE(d.tracks[1].url.path(), QString("/api/items/li_fixture_threefile/file/ino2"));
        QCOMPARE(QUrlQuery(d.tracks[1].url).queryItemValue("token"), token());
        QVERIFY(srv->last().path.contains("expanded=1"));
    }
    void descriptionHtmlBecomesText()
    {
        QCOMPARE(abp::parse::plainDescription(QStringLiteral("<p>One &amp; two</p><p>Second<br>line</p>")), QStringLiteral("One & two\nSecond\nline"));
        QCOMPARE(abp::parse::plainDescription(QStringLiteral("<ul><li>a</li><li>b</li></ul>")), QStringLiteral("\u2022 a\n\u2022 b"));
        QCOMPARE(abp::parse::plainDescription(QStringLiteral("  plain 2 < 3 text ")), QStringLiteral("plain 2 < 3 text"));
    }
    void itemDetailLegacyAudioFiles()
    {
        srv->legacy = true;
        authed();
        QSignalSpy sp(c, &AbsClient::itemDetailReady);
        c->fetchItemDetail("li_fixture_threefile");
        QVERIFY(sp.wait());
        const BookDetail d = sp.first().at(0).value<BookDetail>();
        QCOMPARE(d.tracks.size(), 3);
        QCOMPARE(d.tracks[2].startOffsetSec, 3600.5 + 3000.25);
        QCOMPARE(d.tracks[2].url.path(), QString("/api/items/li_fixture_threefile/file/ino3"));
    }
    void itemNotFound()
    {
        authed();
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->fetchItemDetail("nope");
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(2).toBool(), false);
        QVERIFY(f.first().at(1).toString().contains("Not Found"));
    }

    void startSessionBuildsPlaybackSession()
    {
        authed();
        qRegisterMetaType<abp::PlaybackSession>();
        QSignalSpy sp(c, &IPlaybackBackend::sessionStarted);
        c->startSession("li_fixture_threefile");
        QVERIFY(sp.wait());
        const auto s = sp.first().at(0).value<PlaybackSession>();
        QCOMPARE(s.sessionId, QString("play_fixture_1"));
        QCOMPARE(s.bookId, QString("li_fixture_threefile"));
        QCOMPARE(s.title, QString("The Fixture Book"));
        QCOMPARE(s.author, QString("Ada Example"));
        QCOMPARE(s.narrator, QString("Ben Reader"));
        QCOMPARE(s.startSec, 4200.5);
        QCOMPARE(s.durationSec, 3600.5 + 3000.25 + 1800.0);
        QCOMPARE(s.chapters.size(), 3);
        QCOMPARE(s.tracks.size(), 3);
        QCOMPARE(s.tracks[2].startOffsetSec, 6600.75);
        QCOMPARE(s.tracks[0].mime, QString("audio/mpeg"));
        // stream urls are absolute, point at the server, carry the token
        QCOMPARE(s.tracks[0].url.host(), QString("127.0.0.1"));
        QCOMPARE(s.tracks[0].url.path(), QString("/public/session/play_fixture_1/track/1"));
        QCOMPARE(QUrlQuery(s.tracks[0].url).queryItemValue("token"), token());
        QVERIFY(s.coverUrl.toString().contains("/cover"));
        // request body
        const auto body = srv->last().json();
        QCOMPARE(body.value("forceDirectPlay").toBool(), true);
        QVERIFY(body.value("supportedMimeTypes").toArray().size() > 3);
        QVERIFY(body.value("deviceInfo").toObject().contains("deviceId"));
    }
    void startSessionFailure()
    {
        authed();
        QSignalSpy f(c, &IPlaybackBackend::sessionFailed);
        c->startSession("missing-book");
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(0).toString(), QString("missing-book"));
        QVERIFY(!f.first().at(1).toString().isEmpty());
    }
    void syncAndCloseBodies()
    {
        authed();
        QSignalSpy started(c, &IPlaybackBackend::sessionStarted);
        c->startSession("li_fixture_threefile");
        QVERIFY(started.wait());

        QSignalSpy synced(c, &AbsClient::sessionSynced);
        c->syncSession("play_fixture_1", 4215.25, 15.0);
        QVERIFY(synced.wait());
        auto r = srv->last();
        QCOMPARE(r.path, QByteArray("/api/session/play_fixture_1/sync"));
        QCOMPARE(r.method, QByteArray("POST"));
        QCOMPARE(r.headers.value("authorization"), QByteArray("Bearer ") + MockAbs::kToken);
        QCOMPARE(r.json().value("currentTime").toDouble(), 4215.25);
        QCOMPARE(r.json().value("timeListened").toDouble(), 15.0);
        QCOMPARE(r.json().value("duration").toDouble(), 8400.75);   // remembered from the session

        QSignalSpy closed(c, &AbsClient::sessionClosed);
        c->closeSession("play_fixture_1", 4300.0, 3.5);
        QVERIFY(closed.wait());
        r = srv->last();
        QCOMPARE(r.path, QByteArray("/api/session/play_fixture_1/close"));
        QCOMPARE(r.json().value("currentTime").toDouble(), 4300.0);
        QCOMPARE(r.json().value("timeListened").toDouble(), 3.5);
    }
    void syncBodyClampsNegatives()
    {
        const auto o = AbsClient::syncBody(-5, -1, 0);
        QCOMPARE(o.value("currentTime").toDouble(), 0.0);
        QCOMPARE(o.value("timeListened").toDouble(), 0.0);
        QVERIFY(!o.contains("duration"));
    }
    void syncFailureReported()
    {
        authed();
        srv->forceStatus = 500;
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->syncSession("x", 1, 1);
        QVERIFY(f.wait());
        QCOMPARE(f.first().at(0).toString(), QString("sync"));
    }
    void errorTextNeverContainsToken()
    {
        authed();
        srv->forceStatus = 500;
        srv->forceBody = QByteArray("oops ") + MockAbs::kToken + " leaked";
        QSignalSpy f(c, &AbsClient::requestFailed);
        c->fetchLibraries();
        QVERIFY(f.wait());
        QVERIFY(!f.first().at(1).toString().contains(token()));
        QVERIFY(f.first().at(1).toString().contains("***"));
    }
    void coverUrlShape()
    {
        authed();
        const QUrl u = c->coverUrl("abc", 300);
        QCOMPARE(u.path(), QString("/api/items/abc/cover"));
        QCOMPARE(QUrlQuery(u).queryItemValue("width"), QString("300"));
        QCOMPARE(QUrlQuery(u).queryItemValue("token"), token());
        c->setToken({});
        QVERIFY(!c->coverUrl("abc").toString().contains("token"));
    }
    void coverUrlKeepsPathPrefix()
    {
        c->setServerUrl(QUrl("https://h.example.com/abs"));
        authed();
        QCOMPARE(c->coverUrl("abc").path(), QString("/abs/api/items/abc/cover"));
    }
};

QTEST_MAIN(TstClient)
#include "tst_client.moc"
