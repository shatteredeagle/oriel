// SPDX-License-Identifier: MIT
// RealtimeClient (socket.io v4 over QWebSocket) against a fake Audiobookshelf socket endpoint: engine.io handshake, auth,
// progress events, ping/pong, reconnect with backoff, token refresh after auth_failed, extra headers on the handshake.
#include "fake_socketio.h"
#include "mock_server.h"
#include "realtime_client.h"
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

class TstRealtime : public QObject {
    Q_OBJECT
    FakeSocketIo *fake = nullptr;
    AbsClient *client = nullptr;
    RealtimeClient *rt = nullptr;
private slots:
    void init()
    {
        fake = new FakeSocketIo(this);
        client = new AbsClient(this);
        client->setServerUrl(fake->httpUrl());
        client->setToken(QStringLiteral("GOOD"));
        rt = new RealtimeClient(client, this);
        rt->setBackoff(50, 200);
        qRegisterMetaType<abp::BookProgress>();
    }
    void cleanup() { delete rt; delete client; delete fake; }

    void packetParsing()
    {
        auto p = RealtimeClient::parsePacket(QStringLiteral("0{\"sid\":\"x\"}"));
        QCOMPARE(p.type, QChar('0'));
        QCOMPARE(p.payload, QStringLiteral("{\"sid\":\"x\"}"));
        p = RealtimeClient::parsePacket(QStringLiteral("42[\"a\",{}]"));
        QCOMPARE(p.type, QChar('4'));
        QCOMPARE(p.sub, QChar('2'));
        QCOMPARE(p.payload, QStringLiteral("[\"a\",{}]"));
        QCOMPARE(RealtimeClient::parsePacket(QStringLiteral("2")).type, QChar('2'));
        QVERIFY(RealtimeClient::parsePacket({}).type.isNull());
    }

    void socketUrlFollowsTheServerUrl()
    {
        AbsClient c;
        RealtimeClient r(&c);
        c.setServerUrl(QUrl("https://abs.example.com/prefix/"));
        QCOMPARE(r.socketUrl().toString(), QStringLiteral("wss://abs.example.com/prefix/socket.io/?EIO=4&transport=websocket"));
        c.setServerUrl(QUrl("http://tower.lan:13378"));
        QCOMPARE(r.socketUrl().toString(), QStringLiteral("ws://tower.lan:13378/socket.io/?EIO=4&transport=websocket"));
    }

    void handshakeThenAuthThenOnline()
    {
        QSignalSpy online(rt, &RealtimeClient::onlineChanged);
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QCOMPARE(online.count(), 1);
        QCOMPARE(fake->received.value(0), QStringLiteral("40"));   // namespace connect first, auth only after the server's 40
        QCOMPARE(fake->authAttempts, 1);
        QCOMPARE(fake->lastAuthToken, QStringLiteral("GOOD"));
        QVERIFY(fake->lastPath.contains("/socket.io/"));
        QVERIFY(fake->lastPath.contains("EIO=4"));
        QVERIFY(fake->lastPath.contains("transport=websocket"));
    }

    void answersServerPingsWithPong()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        fake->sendRaw(QStringLiteral("2"));
        fake->sendRaw(QStringLiteral("2"));
        QTRY_COMPARE(fake->pongs, 2);
    }

    void linkSummaryReportsHandshakeAndFrameCounts()
    {
        fake->pingIntervalMs = 12345;
        fake->pingTimeoutMs = 6789;
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QCOMPARE(rt->pingIntervalMs(), 12345);   // the handshake values drive the watchdog, and the log shows them
        QCOMPARE(rt->pingTimeoutMs(), 6789);
        const int before = rt->framesReceived();
        fake->sendRaw(QStringLiteral("2"));
        QTRY_COMPARE(rt->pingsReceived(), 1);
        QTRY_COMPARE(fake->pongs, 1);
        QVERIFY(rt->framesReceived() > before);
        const QString sum = rt->linkSummary();
        QVERIFY2(sum.contains(QStringLiteral("ping 12345/6789 ms")), qPrintable(sum));
        QVERIFY2(sum.contains(QStringLiteral("pings 1, pongs sent 1")), qPrintable(sum));
        QVERIFY2(sum.contains(QStringLiteral("last frame ")) && !sum.contains(QStringLiteral("last frame - ")), qPrintable(sum));
    }

    void progressEventIsParsed()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QSignalSpy spy(rt, &RealtimeClient::progressUpdated);
        fake->progressEvent("li_book", 1234.5, 1700000000000, "Chrome on Mac", "epubcfi(/6/4)", 0.25);
        QTRY_COMPARE(spy.count(), 1);
        const auto args = spy.takeFirst();
        QCOMPARE(args.at(0).toString(), QStringLiteral("li_book"));
        const BookProgress bp = args.at(1).value<BookProgress>();
        QCOMPARE(bp.currentSec, 1234.5);
        QCOMPARE(bp.lastUpdate, qint64(1700000000000));
        QCOMPARE(bp.ebookLocation, QStringLiteral("epubcfi(/6/4)"));
        QCOMPARE(bp.ebookProgress, 0.25);
        QCOMPARE(bp.id, QStringLiteral("prog-li_book"));
        QCOMPARE(args.at(2).toString(), QStringLiteral("Chrome on Mac"));
    }

    void userUpdatedCarriesTheWholeProgressList()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QSignalSpy spy(rt, &RealtimeClient::progressListUpdated);
        fake->userUpdatedEvent(QJsonArray{
            QJsonObject{{"id", "r1"}, {"libraryItemId", "li_a"}, {"episodeId", QJsonValue::Null}, {"currentTime", 12.5}, {"progress", 0.1}, {"lastUpdate", 5.0}},
            QJsonObject{{"id", "r2"}, {"libraryItemId", "li_b"}, {"episodeId", "ep"}, {"currentTime", 1}}});   // a podcast episode: skipped
        QTRY_COMPARE(spy.count(), 1);
        const auto all = spy.at(0).at(0).value<QHash<QString, BookProgress>>();
        QCOMPARE(all.size(), 1);
        QCOMPARE(all.value("li_a").currentSec, 12.5);
    }

    void unknownDeviceDescriptionIsDropped()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QSignalSpy spy(rt, &RealtimeClient::progressUpdated);
        fake->progressEvent("li_book", 1, 1, "null null / null");
        QTRY_COMPARE(spy.count(), 1);
        QVERIFY(spy.at(0).at(2).toString().isEmpty());
    }

    void podcastEpisodeEventsAreIgnored()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QSignalSpy spy(rt, &RealtimeClient::progressUpdated);
        fake->emitEvent("user_item_progress_updated", QJsonObject{{"id", "x"}, {"data", QJsonObject{{"libraryItemId", "li_pod"}, {"episodeId", "ep1"}, {"currentTime", 5}}}});
        fake->emitEvent("something_else", QJsonObject{});
        fake->progressEvent("li_book", 7, 1);
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("li_book"));
    }

    void reconnectsAfterTheServerDropsIt()
    {
        QSignalSpy online(rt, &RealtimeClient::onlineChanged);
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        fake->dropClients();
        QTRY_VERIFY(!rt->isOnline());
        QTRY_VERIFY_WITH_TIMEOUT(rt->isOnline(), 10000);
        QCOMPARE(fake->connections, 2);
        QCOMPARE(fake->authAttempts, 2);
        QVERIFY(rt->reconnects() >= 1);
    }

    void keepsRetryingWhileTheServerIsDown()
    {
        delete fake;
        fake = nullptr;
        client->setServerUrl(QUrl("http://127.0.0.1:1"));   // nothing listens
        rt->start();
        // wait for the retries instead of a fixed 600 ms: a refused connect to a closed port takes 1-2 s on Windows (SYN retries)
        QTRY_VERIFY2_WITH_TIMEOUT(rt->reconnects() >= 2, "backoff retries", 20000);
        QVERIFY(!rt->isOnline());
        QVERIFY(rt->isRunning());
        rt->stop();
        QVERIFY(!rt->isRunning());
        const int n = rt->reconnects();
        QTest::qWait(300);
        QCOMPARE(rt->reconnects(), n);   // stopped means stopped
    }

    void reconnectNowOpensANewConnection()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        rt->reconnectNow();
        QTRY_COMPARE(fake->connections, 2);
        QTRY_VERIFY(rt->isOnline());
    }

    void stopClosesTheSocket()
    {
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        rt->stop();
        QVERIFY(!rt->isOnline());
        QTRY_VERIFY(!fake->hasClient());
    }

    void deadLinkIsDetectedWhenPingsStop()
    {
        fake->pingIntervalMs = 100;
        fake->pingTimeoutMs = 100;   // watchdog = interval + timeout + 2 s
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QTRY_VERIFY_WITH_TIMEOUT(fake->connections >= 2, 15000);   // never pinged: the client gave up and reconnected
    }

    void authFailureWithoutRefreshTokenKeepsRetryingSlowly()
    {
        client->setToken(QStringLiteral("BAD"));
        rt->start();
        QTRY_VERIFY(fake->authAttempts >= 1);
        QVERIFY(!rt->isOnline());
        QTRY_VERIFY_WITH_TIMEOUT(fake->authAttempts >= 2, 3000);   // backoff, not a hot loop
        QVERIFY(!rt->isOnline());
    }

    void authFailureRefreshesTheTokenOnce()
    {
        MockAbs http;
        http.validToken = "OLD";
        http.refreshTokenValue = "REFRESH";
        http.nextAccess = "GOOD";
        client->setServerUrl(http.url());
        // the socket endpoint lives on its own port: point the client at the fake for the websocket, at the mock for /auth/refresh
        // by serving both from the fake host is not possible, so test through the pieces: refresh then reconnect with the new token
        client->setRefreshToken(QStringLiteral("REFRESH"));
        client->setToken(QStringLiteral("OLD"));
        QSignalSpy refreshed(client, &AbsClient::tokenRefreshed);
        bool ok = false;
        client->refreshAccessToken([&ok](bool r) { ok = r; });
        QTRY_VERIFY(ok);
        QCOMPARE(refreshed.count(), 1);
        QCOMPARE(client->token(), QStringLiteral("GOOD"));
        client->setServerUrl(fake->httpUrl());
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QCOMPARE(fake->lastAuthToken, QStringLiteral("GOOD"));
    }

    void extraHeadersTravelWithTheHandshake()
    {
        client->setExtraHeaders({{"CF-Access-Client-Id", "id-123"}, {"CF-Access-Client-Secret", "s3cret"}});
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QCOMPARE(fake->lastRequest.rawHeader("CF-Access-Client-Id"), QByteArray("id-123"));
        QCOMPARE(fake->lastRequest.rawHeader("CF-Access-Client-Secret"), QByteArray("s3cret"));
    }

    void httpRequestsCarryTheSameExtraHeaders()
    {
        MockAbs http;
        client->setServerUrl(http.url());
        client->setToken(QString::fromLatin1(MockAbs::kToken));
        client->setExtraHeaders({{"X-Gateway-Key", "k1"}});
        client->fetchMe();
        QTRY_VERIFY(!http.seen.isEmpty());
        QCOMPARE(http.last().headers.value("x-gateway-key"), QByteArray("k1"));
        QVERIFY(http.last().headers.value("authorization").startsWith("Bearer "));   // ours is never replaced
    }

    void headerLinesParse()
    {
        const auto h = AbsClient::parseHeaderLines(QStringLiteral("CF-Access-Client-Id: abc\n\n  X-Two :  v 2  \nbad line\nAuthorization: nope\nBad Name: x\n: empty\nHost: evil"));
        QCOMPARE(h.size(), 2);
        QCOMPARE(h.at(0).first, QByteArray("CF-Access-Client-Id"));
        QCOMPARE(h.at(0).second, QByteArray("abc"));
        QCOMPARE(h.at(1).first, QByteArray("X-Two"));
        QCOMPARE(h.at(1).second, QByteArray("v 2"));
        QVERIFY(AbsClient::parseHeaderLines({}).isEmpty());
    }

    void noExtraHeadersByDefault()
    {
        QVERIFY(client->extraHeaders().isEmpty());
        rt->start();
        QTRY_VERIFY(rt->isOnline());
        QVERIFY(fake->lastRequest.rawHeader("CF-Access-Client-Id").isEmpty());
    }
};

QTEST_GUILESS_MAIN(TstRealtime)
#include "tst_realtime.moc"
