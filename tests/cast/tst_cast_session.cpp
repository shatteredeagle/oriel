// SPDX-License-Identifier: MIT
#include "cast_log.h"
#include "cast_session.h"
#include "fake_cast_receiver.h"
#include <QSignalSpy>
#include <QtTest>
#include <algorithm>

using namespace abp::cast;
using casttest::FakeCastReceiver;

namespace {
CastSession::Options fast()
{
    CastSession::Options o;
    o.channel.pingMs = 200;
    o.channel.silenceMs = 800;
    o.channel.connectTimeoutMs = 1500;
    o.requestTimeoutMs = 2000;
    o.launchTimeoutMs = 1000;
    o.loadTimeoutMs = 1000;
    o.reconnectWindowMs = 1500;
    o.reconnectDelayMs = 100;
    o.driftCheckMs = 200;
    return o;
}
LoadRequest req(double start = 0, bool autoplay = true)
{
    LoadRequest r;
    r.url = QUrl(QStringLiteral("http://abs.example.test/public/session/abc/track/1"));
    r.contentType = QStringLiteral("audio/mp4");
    r.title = QStringLiteral("A Book");
    r.artist = QStringLiteral("An Author");
    r.startSec = start;
    r.autoplay = autoplay;
    return r;
}
}

namespace {
QStringList g_log;
QtMessageHandler g_prev = nullptr;
void captureHandler(QtMsgType type, const QMessageLogContext &ctx, const QString &msg)
{
    g_log << msg;
    if (g_prev) g_prev(type, ctx, msg);
}
QString logText() { return g_log.join(QLatin1Char('\n')); }
}

class TstCastSession : public QObject {
    Q_OBJECT
    FakeCastReceiver *rx = nullptr;
    CastSession *s = nullptr;
    QVector<CastMedia> media;
    QStringList failures, losses;
    int reconnecting = 0, reconnected = 0, ready = 0, rateBad = 0;

    void make(const CastSession::Options &o = fast())
    {
        s = new CastSession(o, this);
        connect(s, &CastSession::mediaStatus, this, [this](const CastMedia &m) { media.append(m); });
        connect(s, &CastSession::loadFailed, this, [this](const QString &w, bool) { failures << w; });
        connect(s, &CastSession::lost, this, [this](const QString &w) { losses << w; });
        connect(s, &CastSession::reconnecting, this, [this] { ++reconnecting; });
        connect(s, &CastSession::reconnected, this, [this] { ++reconnected; });
        connect(s, &CastSession::deviceReady, this, [this] { ++ready; });
        connect(s, &CastSession::rateUnsupported, this, [this] { ++rateBad; });
    }
    void connectAndWait()
    {
        s->open(QStringLiteral("127.0.0.1"), rx->port());
        QTRY_VERIFY2_WITH_TIMEOUT(s->state() == CastSession::State::Connected || !losses.isEmpty(), "no answer", 5000);
        QVERIFY2(losses.isEmpty(), qPrintable(losses.join(QLatin1Char('|'))));
    }
    void loadAndWait(const LoadRequest &r)
    {
        s->load(r);
        QTRY_VERIFY_WITH_TIMEOUT(!media.isEmpty(), 5000);
    }

private slots:
    void init()
    {
        rx = new FakeCastReceiver(this);
        if (!FakeCastReceiver::available()) QSKIP("the openssl command line tool is needed to make a test certificate");
        QVERIFY(rx->listen());
        media.clear(); failures.clear(); losses.clear();
        g_log.clear();
        g_prev = qInstallMessageHandler(captureHandler);
        reconnecting = reconnected = ready = rateBad = 0;
        make();
    }
    void cleanup() { qInstallMessageHandler(g_prev); delete s; delete rx; s = nullptr; rx = nullptr; }

    void urlShapeHidesIdsAndQueries()
    {
        const QUrl u(QStringLiteral("https://abs.example.test:8443/public/session/0a1b2c3d-aaaa-bbbb-cccc-1234567890ab/track/2?token=SECRETTOKEN#frag"));
        QCOMPARE(castUrlShape(u), QStringLiteral("https://abs.example.test:8443/public/session/<session>/track/2"));
        QCOMPARE(castUrlShape(QUrl(QStringLiteral("http://h/api/items/0123456789abcdef0123456789abcdef/cover"))), QStringLiteral("http://h/api/items/<id>/cover"));
        QVERIFY(!castScrub(QStringLiteral("bad http://x.test/a?token=abc def")).contains(QLatin1String("token")));
        QVERIFY(!castScrub(QStringLiteral("key ABCDEFGHIJKLMNOPQRSTUVWXYZ012345678 end")).contains(QLatin1String("ABCDEFGH")));
    }
    void normalLoadWritesTheStepsToTheLog()
    {
        connectAndWait();
        LoadRequest r = req(12.5);
        r.url = QUrl(QStringLiteral("http://abs.example.test/public/session/abc/track/1?token=SECRETTOKEN"));
        loadAndWait(r);
        s->pause();
        QTRY_VERIFY_WITH_TIMEOUT(logText().contains(QLatin1String("PAUSE sent")), 3000);
        s->seek(30);
        s->play();
        QTRY_VERIFY_WITH_TIMEOUT(logText().contains(QLatin1String("PLAY sent")), 3000);
        const QString l = logText();
        for (const char *want : {"cast: TLS connect to 127.0.0.1", "cast: TLS connected", "cast: CONNECT to the receiver", "cast: the device answered",
                                 "cast: LAUNCH app CC1AD845 sent (request", "transport id obtained",
                                 "cast: LOAD sent (request", "audio/mp4, autoplay yes, start 13 s, http://abs.example.test/public/session/<session>/track/1",
                                 "cast: media status change: playerState PLAYING", "cast: SEEK sent", "cast: state Connected -> Launching"})
            QVERIFY2(l.contains(QLatin1String(want)), want);
        QVERIFY(!l.contains(QLatin1String("abc")));
        QVERIFY(!l.contains(QLatin1String("SECRETTOKEN")));
        QVERIFY(!l.contains(QLatin1String("token=")));
        QVERIFY(!l.contains(QLatin1String("cover")));
    }
    void periodicStatusIsLoggedRarely()
    {
        connectAndWait();
        loadAndWait(req(0));
        QTest::qWait(1200);   // drift checks every 200 ms: many unchanged statuses
        int periodic = 0;
        for (const QString &m : g_log) if (m.contains(QLatin1String("media status periodic"))) ++periodic;
        QVERIFY2(periodic <= 1, qPrintable(QString::number(periodic)));
    }
    void loadFailedIsLogged()
    {
        rx->failLoad = true;
        connectAndWait();
        s->load(req(0));
        QTRY_VERIFY_WITH_TIMEOUT(!failures.isEmpty(), 5000);
        const QString l = logText();
        QVERIFY(l.contains(QLatin1String("cast: LOAD_FAILED for request")));
        QVERIFY(l.contains(QLatin1String("detailCode")));
        QVERIFY(l.contains(QLatin1String("cast: load failed (the device refused)")));
        QVERIFY(!l.contains(QLatin1String("/session/abc")));
    }
    void socketErrorIsLogged()
    {
        const quint16 port = rx->port();
        rx->closeServer();
        s->open(QStringLiteral("127.0.0.1"), port);
        QTRY_COMPARE_WITH_TIMEOUT(losses.size(), 1, 5000);
        const QString l = logText();
        QVERIFY(l.contains(QLatin1String("cast: TLS connect to 127.0.0.1")));
        QVERIFY(l.contains(QLatin1String("cast: socket error:")));
        QVERIFY(l.contains(QLatin1String("cast: connection down:")));
        QVERIFY(l.contains(QLatin1String("cast: session lost:")));
    }
    void handshakeConnectsAndTouchesNothing()
    {
        connectAndWait();
        QCOMPARE(ready, 1);
        QCOMPARE(rx->count(QStringLiteral("CONNECT")), 1);
        QCOMPARE(rx->count(QStringLiteral("GET_STATUS")), 1);
        QCOMPARE(rx->received.first().value("_dst").toString(), QStringLiteral("receiver-0"));
        QCOMPARE(rx->count(QStringLiteral("LAUNCH")), 0);      // nothing starts until something is loaded
        QCOMPARE(rx->count(QStringLiteral("SET_VOLUME")), 0);  // and the device volume is never touched on connect
        // heartbeat runs on its own
        QTRY_VERIFY_WITH_TIMEOUT(rx->count(QStringLiteral("PING")) >= 1, 3000);
    }
    void connectFailureIsReported()
    {
        const quint16 port = rx->port();
        rx->closeServer();
        s->open(QStringLiteral("127.0.0.1"), port);
        QTRY_COMPARE_WITH_TIMEOUT(losses.size(), 1, 5000);
        QCOMPARE(s->state(), CastSession::State::Disconnected);
    }
    void loadLaunchesTheDefaultReceiverAndLoadsThePublicUrl()
    {
        connectAndWait();
        loadAndWait(req(12.5));
        QCOMPARE(rx->count(QStringLiteral("LAUNCH")), 1);
        QCOMPARE(rx->last(QStringLiteral("LAUNCH")).value("appId").toString(), QStringLiteral("CC1AD845"));
        // the transport is connected before media messages go to it
        bool sawTransportConnect = false;
        for (const QJsonObject &o : rx->received)
            if (o.value("type").toString() == QLatin1String("CONNECT") && o.value("_dst").toString() == QLatin1String("T1")) sawTransportConnect = true;
        QVERIFY(sawTransportConnect);
        const QJsonObject l = rx->last(QStringLiteral("LOAD"));
        QCOMPARE(l.value("_dst").toString(), QStringLiteral("T1"));
        QCOMPARE(l.value("media").toObject().value("contentId").toString(), req().url.toString());
        QCOMPARE(l.value("media").toObject().value("contentType").toString(), QStringLiteral("audio/mp4"));
        QCOMPARE(l.value("media").toObject().value("streamType").toString(), QStringLiteral("BUFFERED"));
        QCOMPARE(l.value("currentTime").toDouble(), 12.5);
        QVERIFY(l.value("autoplay").toBool());
        QCOMPARE(media.last().state, QStringLiteral("PLAYING"));
        QVERIFY(qAbs(media.last().currentTime - 12.5) < 1.0);
        QCOMPARE(media.last().duration, 3600.0);
        QVERIFY(!QString::fromUtf8(rx->wire).contains(QLatin1String("token")));
    }

    void transportCommandsAnswerWithStatus()
    {
        connectAndWait();
        loadAndWait(req(0));
        media.clear();
        s->pause();
        QTRY_COMPARE_WITH_TIMEOUT(media.isEmpty() ? QString() : media.last().state, QStringLiteral("PAUSED"), 3000);
        media.clear();
        s->seek(1800.25);
        QTRY_VERIFY_WITH_TIMEOUT(!media.isEmpty() && qAbs(media.last().currentTime - 1800.25) < 0.5, 3000);
        QCOMPARE(rx->last(QStringLiteral("SEEK")).value("currentTime").toDouble(), 1800.25);
        media.clear();
        s->play();
        QTRY_COMPARE_WITH_TIMEOUT(media.isEmpty() ? QString() : media.last().state, QStringLiteral("PLAYING"), 3000);
        media.clear();
        s->setRate(1.5);
        // the periodic status check may answer first with the old rate: wait for the one that carries the new rate
        QTRY_VERIFY_WITH_TIMEOUT(!media.isEmpty() && media.last().rate == 1.5, 3000);
        QCOMPARE(rateBad, 0);
    }
    void commandsBeforeTheLoadAnswersJoinTheLoad()
    {
        connectAndWait();
        s->load(req(5, false));
        s->play();            // same turn: becomes autoplay
        s->seek(42);          // and the start position
        QTRY_VERIFY_WITH_TIMEOUT(!media.isEmpty(), 5000);
        const QJsonObject l = rx->last(QStringLiteral("LOAD"));
        QVERIFY(l.value("autoplay").toBool());
        QCOMPARE(l.value("currentTime").toDouble(), 42.0);
        QCOMPARE(rx->count(QStringLiteral("LOAD")), 1);
    }
    void rateTheDeviceIgnoresIsReported()
    {
        rx->ignoreRate = true;
        connectAndWait();
        loadAndWait(req(0));
        s->setRate(1.5);
        QTRY_COMPARE_WITH_TIMEOUT(rateBad, 1, 3000);
    }
    void volumeAndMuteAreSeparateMessages()
    {
        connectAndWait();
        s->setDeviceVolume(0.2);
        s->setDeviceMuted(true);
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("SET_VOLUME")), 2, 3000);
        for (const QJsonObject &o : rx->received) {
            if (o.value("type").toString() != QLatin1String("SET_VOLUME")) continue;
            const QJsonObject v = o.value("volume").toObject();
            QVERIFY(v.contains("level") != v.contains("muted"));
        }
        QCOMPARE(rx->volume, 0.2);
        QVERIFY(rx->muted);
    }

    void loadErrorsAreReported()
    {
        rx->failLoad = true;
        connectAndWait();
        s->load(req());
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 1, 5000);
        QCOMPARE(s->state(), CastSession::State::Ready);     // the session stays usable
        rx->failLoad = false;
        rx->errorOnLoad = true;                               // idle with reason ERROR
        s->load(req());
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 2, 5000);
        rx->errorOnLoad = false;
        rx->silentLoad = true;                                // no answer at all: times out
        s->load(req());
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 3, 5000);
    }
    void launchErrorsAreReported()
    {
        rx->refuseLaunch = true;
        connectAndWait();
        s->load(req());
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 1, 5000);
        QCOMPARE(s->state(), CastSession::State::Connected);
        rx->refuseLaunch = false;
        rx->silentLaunch = true;
        s->load(req());
        QTRY_COMPARE_WITH_TIMEOUT(failures.size(), 2, 5000);
    }
    void droppedConnectionReconnectsToTheSameApp()
    {
        connectAndWait();
        loadAndWait(req(10));
        rx->dropConnection();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected, 1, 6000);
        QCOMPARE(reconnecting, 1);
        QCOMPARE(rx->connections, 2);
        QCOMPARE(rx->attempts, 2);                              // and none was started and abandoned on the way
        QCOMPARE(s->state(), CastSession::State::Ready);
        QCOMPARE(rx->count(QStringLiteral("LOAD")), 1);       // no second load: the app and its media were still there
        media.clear();
        s->pause();
        QTRY_VERIFY_WITH_TIMEOUT(!media.isEmpty(), 3000);
        QVERIFY(losses.isEmpty());
    }

    // The retry timer must not abort an attempt that is still connecting: with a retry delay far shorter than a TLS handshake
    // the device used to see several connections for one drop.
    void aSlowReconnectIsNotAbortedByTheRetryTimer()
    {
        delete s;
        CastSession::Options o = fast();
        o.reconnectDelayMs = 1;
        o.reconnectWindowMs = 5000;
        make(o);
        connectAndWait();
        loadAndWait(req(10));
        rx->dropConnection();
        QTRY_COMPARE_WITH_TIMEOUT(reconnected, 1, 6000);
        QCOMPARE(rx->connections, 2);
        QCOMPARE(rx->attempts, 2);
        QVERIFY(losses.isEmpty());
    }
    void deviceGoneEndsTheSession()
    {
        connectAndWait();
        loadAndWait(req());
        rx->closeServer();
        rx->dropConnection();
        QTRY_COMPARE_WITH_TIMEOUT(losses.size(), 1, 8000);
        QCOMPARE(s->state(), CastSession::State::Disconnected);
    }
    void anotherSenderTakingOverEndsTheSession()
    {
        connectAndWait();
        loadAndWait(req());
        rx->otherAppTakesOver();
        QTRY_COMPARE_WITH_TIMEOUT(losses.size(), 1, 3000);
    }
    void closedPlayerEndsTheSession()
    {
        connectAndWait();
        loadAndWait(req());
        rx->closeTransport();
        QTRY_COMPARE_WITH_TIMEOUT(losses.size(), 1, 3000);
    }
    void silentDeviceIsDetected()
    {
        connectAndWait();
        loadAndWait(req());
        rx->stallHeartbeat = true;                            // stops answering everything
        QTRY_VERIFY_WITH_TIMEOUT(reconnecting >= 1, 6000);
    }
    void closeStopsTheAppAndHangsUp()
    {
        connectAndWait();
        loadAndWait(req());
        s->close(true);
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("STOP")), 1, 3000);
        QCOMPARE(rx->last(QStringLiteral("STOP")).value("sessionId").toString(), QStringLiteral("S1"));
        QCOMPARE(s->state(), CastSession::State::Disconnected);
        QVERIFY(losses.isEmpty());                            // our own close is not a loss
    }
    void externalChangesArriveAsStatus()
    {
        connectAndWait();
        loadAndWait(req());
        // A routine status that was already in flight (still PLAYING) can land before the one the change produces, so wait for the
        // status we expect instead of judging the first one that arrives (macOS runners hit this).
        media.clear();
        rx->externalPause();
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(media.begin(), media.end(), [](const auto &m) { return m.state == QLatin1String("PAUSED"); }), 3000);
        media.clear();
        rx->finishMedia();
        QTRY_VERIFY_WITH_TIMEOUT(std::any_of(media.begin(), media.end(),
                                             [](const auto &m) { return m.state == QLatin1String("IDLE") && m.idleReason == QLatin1String("FINISHED"); }), 3000);
    }

    void aNewLoadKeepsTheChosenSpeed()
    {
        connectAndWait();
        loadAndWait(req(0));
        s->setRate(1.5);
        QTRY_VERIFY_WITH_TIMEOUT(rx->rate == 1.5, 3000);
        media.clear();
        s->load(req(0));                                     // the receiver starts a new media at 1x
        QTRY_VERIFY_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")) == 2, 3000);
        QTRY_VERIFY_WITH_TIMEOUT(rx->rate == 1.5, 3000);
    }
    void stoppingBeforeTheLoadAnswerStopsTheMediaWhenItArrives()
    {
        connectAndWait();
        s->load(req(0));
        QTRY_VERIFY_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")) == 1, 5000);
        s->stopMedia();                                      // possibly before the answer is here
        QTRY_VERIFY_WITH_TIMEOUT(rx->state == QLatin1String("IDLE") || rx->count(QStringLiteral("STOP")) >= 1, 3000);
    }
};

QTEST_GUILESS_MAIN(TstCastSession)
#include "tst_cast_session.moc"
