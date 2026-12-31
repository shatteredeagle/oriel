// SPDX-License-Identifier: MIT
// PlayerController + RoutingAudioOutput + CastAudioOutput + CastController against the fake receiver: the whole casting path
// except the real device. Time-driven parts run on real (short) timers, the position checks use tolerances.
#include "cast_audio_output.h"
#include "cast_controller.h"
#include "fake_cast_receiver.h"
#include "fakes.h"
#include "playercontroller.h"
#include <QSignalSpy>
#include <QtTest>

using namespace abp;
using namespace abp::cast;
using casttest::FakeCastReceiver;
using abptest::FakeBackend;
using abptest::FakeOutput;
using abptest::BackendCall;

namespace {
const char *kToken = "SECRET-LONG-LIVED-TOKEN";
QUrl tokenUrl(int i) { return QUrl(QStringLiteral("http://abs.example.test/api/items/x/file/%1?token=%2").arg(i).arg(QLatin1String(kToken))); }
QUrl publicUrl(const QString &sid, int i) { return QUrl(QStringLiteral("http://abs.example.test/public/session/%1/track/%2").arg(sid).arg(i)); }

PlaybackSession makeSession(double start, bool withPublic = true)
{
    PlaybackSession s;
    s.sessionId = QStringLiteral("sess1");
    s.bookId = QStringLiteral("book1");
    s.title = QStringLiteral("A Long Book");
    s.author = QStringLiteral("An Author");
    s.durationSec = 1200;
    s.startSec = start;
    for (int i = 1; i <= 2; ++i) {
        AudioTrack t;
        t.index = i; t.startOffsetSec = (i - 1) * 600; t.durationSec = 600; t.url = tokenUrl(i); t.mime = QStringLiteral("audio/mp4");
        if (withPublic) t.publicUrl = publicUrl(s.sessionId, i);
        s.tracks.append(t);
    }
    s.chapters = {{0, "One", 0, 600}, {1, "Two", 600, 1200}};
    return s;
}
}

class TstCastPlayer : public QObject {
    Q_OBJECT
    FakeCastReceiver *rx = nullptr;
    FakeBackend *be = nullptr;
    FakeOutput *local = nullptr;
    CastAudioOutput *castOut = nullptr;
    RoutingAudioOutput *routing = nullptr;
    PlayerController *pc = nullptr;
    CastController *cc = nullptr;
    QString deviceId = QStringLiteral("dev1");

    class FakeDiscovery : public ICastDiscovery {
    public:
        using ICastDiscovery::ICastDiscovery;
        void start() override {}
        void stop() override {}
    };
    FakeDiscovery *disc = nullptr;

    void build()
    {
        rx = new FakeCastReceiver(this);
        if (!FakeCastReceiver::available()) QSKIP("the openssl command line tool is needed to make a test certificate");
        QVERIFY(rx->listen());
        be = new FakeBackend(this);
        local = new FakeOutput(this);
        CastSession::Options so;
        so.channel.pingMs = 200; so.channel.silenceMs = 800; so.requestTimeoutMs = 2000; so.launchTimeoutMs = 1500;
        so.loadTimeoutMs = 1500; so.reconnectWindowMs = 800; so.reconnectDelayMs = 100; so.driftCheckMs = 300;
        castOut = new CastAudioOutput(CastAudioOutput::Options(), so, this);
        routing = new RoutingAudioOutput(local, castOut, this);
        PlayerController::Options po;
        po.tickIntervalMs = 100;
        pc = new PlayerController(be, routing, po, this);
        castOut->setMapper([this](const QUrl &u, CastTrackInfo *info) {
            if (!pc->publicTrackFor(u, &info->publicUrl, &info->mime)) return false;
            info->title = pc->title(); info->author = pc->author();
            return true;
        });
        disc = new FakeDiscovery(this);
        cc = new CastController(routing, disc, this);
        cc->setPlayer(pc);
        CastDevice d;
        d.id = deviceId; d.name = QStringLiteral("Kitchen speaker"); d.host = QStringLiteral("127.0.0.1"); d.port = rx->port();
        emit disc->deviceFound(d);
    }
    void startBook(double start, bool withPublic = true)
    {
        pc->loadBook(QStringLiteral("book1"));
        emit be->sessionStarted(makeSession(start, withPublic));
    }
    void castAndWait()
    {
        cc->connectDevice(deviceId);
        QTRY_COMPARE_WITH_TIMEOUT(cc->state(), QStringLiteral("connected"), 5000);
    }

private slots:
    void init() { build(); }
    void cleanup()
    {
        delete cc; delete pc; delete routing; delete castOut; delete local; delete be; delete rx; delete disc;
        cc = nullptr; pc = nullptr; routing = nullptr; castOut = nullptr; local = nullptr; be = nullptr; rx = nullptr; disc = nullptr;
    }

    void routesAPlayingBookToTheDeviceAtTheSamePosition()
    {
        startBook(100);
        QVERIFY(pc->playing());
        castAndWait();
        QTRY_VERIFY_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")) == 1, 5000);
        const QJsonObject l = rx->last(QStringLiteral("LOAD"));
        QCOMPARE(l.value("media").toObject().value("contentId").toString(), publicUrl(QStringLiteral("sess1"), 1).toString());
        QVERIFY(qAbs(l.value("currentTime").toDouble() - 100.0) < 1.5);
        QVERIFY(l.value("autoplay").toBool());                              // it was playing, it keeps playing
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 3000);
        QVERIFY(!local->playing);                                           // the phone went quiet
        QVERIFY(pc->playing());
        QVERIFY(!QString::fromUtf8(rx->wire).contains(QLatin1String(kToken)));
        QVERIFY(!QString::fromUtf8(rx->wire).contains(QLatin1String("token=")));
        QCOMPARE(rx->count(QStringLiteral("SET_VOLUME")), 0);               // connecting never touches the device volume
        QCOMPARE(cc->deviceName(), QStringLiteral("Kitchen speaker"));
    }

    void aPauseFromOutsideStopsTheListeningClock()
    {
        startBook(100);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        QTest::qWait(1700);                                  // past the command grace period
        const int syncs = be->of(BackendCall::Sync).size();
        rx->externalPause();
        QTRY_VERIFY_WITH_TIMEOUT(!pc->playing(), 3000);
        QVERIFY(be->of(BackendCall::Sync).size() > syncs);   // the position was reported when it paused
        QVERIFY(qAbs(be->of(BackendCall::Sync).last().current - rx->position()) < 2.0);
        rx->externalPlay();
        QTRY_VERIFY_WITH_TIMEOUT(pc->playing(), 3000);
    }
    void speedIsLimitedToWhatTheDeviceDoes()
    {
        startBook(0);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        pc->setRate(2.5);
        QCOMPARE(pc->rate(), 2.0);
        QTRY_COMPARE_WITH_TIMEOUT(rx->rate, 2.0, 3000);
    }
    void aDeviceThatIgnoresSpeedDropsTheLimitAndSaysSo()
    {
        rx->ignoreRate = true;
        startBook(0);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        pc->setRate(1.5);
        QTRY_COMPARE_WITH_TIMEOUT(pc->rate(), 1.0, 3000);
        QVERIFY(!pc->notice().isEmpty());
    }
    void volumeSliderSetsTheDeviceVolumeOnlyWhenMoved()
    {
        startBook(0);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        QCOMPARE(rx->count(QStringLiteral("SET_VOLUME")), 0);
        pc->setVolume(0.3);
        QTRY_COMPARE_WITH_TIMEOUT(rx->volume, 0.3, 3000);
        QVERIFY(!rx->muted);
    }
    void stoppingHandsBackAtTheDevicePosition()
    {
        startBook(100);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        QTest::qWait(1200);
        const double devicePos = rx->position();
        local->sources.clear();
        cc->stopCasting();
        QCOMPARE(cc->state(), QStringLiteral("idle"));
        QVERIFY(!local->sources.isEmpty());
        QVERIFY(qAbs(local->sources.last().second / 1000.0 - devicePos) < 2.0);
        QVERIFY(local->playing);                              // it was playing: it keeps playing, now on the phone
        QVERIFY(pc->playing());
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("STOP")) >= 1, true, 3000);
    }
    void aLostDevicePausesOnThePhoneAtTheLastPosition()
    {
        startBook(100);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        QTest::qWait(500);
        local->sources.clear();
        rx->closeServer();
        rx->dropConnection();
        QTRY_COMPARE_WITH_TIMEOUT(cc->state(), QStringLiteral("idle"), 8000);
        QVERIFY(!cc->error().isEmpty());
        QVERIFY(!pc->playing());
        QVERIFY(!local->playing);                             // never starts sound on the phone by surprise
        QVERIFY(!local->sources.isEmpty());
        QVERIFY(qAbs(local->sources.last().second / 1000.0 - 100.5) < 3.0);
    }
    void aReopenedServerSessionLoadsTheNewPublicUrl()
    {
        startBook(100);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), 1, 5000);
        pc->refreshPublicUrls([](int i) { return publicUrl(QStringLiteral("sess2"), i); });
        pc->rebindOutput();
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), 2, 5000);
        QCOMPARE(rx->last(QStringLiteral("LOAD")).value("media").toObject().value("contentId").toString(),
                 publicUrl(QStringLiteral("sess2"), 1).toString());
    }
    void aBookWithoutAPublicUrlIsRefusedNotSentWithItsToken()
    {
        startBook(0, false);                                  // played from a download: no public form
        castAndWait();
        QTRY_VERIFY_WITH_TIMEOUT(!pc->error().isEmpty(), 3000);
        QCOMPARE(rx->count(QStringLiteral("LOAD")), 0);
        QVERIFY(!QString::fromUtf8(rx->wire).contains(QLatin1String(kToken)));
        QVERIFY(!pc->playing());
    }
    void movingToFollowingFileLoadsItOnTheDevice()
    {
        startBook(595);                                       // 5 s before the end of file 1
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), 1, 5000);
        rx->finishMedia();
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), 2, 5000);
        QCOMPARE(rx->last(QStringLiteral("LOAD")).value("media").toObject().value("contentId").toString(),
                 publicUrl(QStringLiteral("sess1"), 2).toString());
    }

    void playAfterALoadErrorLoadsTheFileAgain()
    {
        rx->failLoad = true;
        startBook(100);
        castAndWait();
        QTRY_VERIFY_WITH_TIMEOUT(!pc->error().isEmpty(), 5000);
        QVERIFY(!pc->playing());
        rx->failLoad = false;
        pc->play();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        QVERIFY(qAbs(rx->position() - 100.0) < 3.0);
    }
    void aFinishedBookPlaysAgainFromTheTop()
    {
        startBook(0);
        castAndWait();
        QTRY_COMPARE_WITH_TIMEOUT(rx->state, QStringLiteral("PLAYING"), 5000);
        const int loads = rx->count(QStringLiteral("LOAD"));
        rx->finishMedia();                                   // file 1 ends: file 2 loads
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), loads + 1, 5000);
        pc->seek(10);                                        // back into file 1 after it ended: a new load
        QTRY_COMPARE_WITH_TIMEOUT(rx->count(QStringLiteral("LOAD")), loads + 2, 5000);
        QCOMPARE(rx->last(QStringLiteral("LOAD")).value("media").toObject().value("contentId").toString(),
                 publicUrl(QStringLiteral("sess1"), 1).toString());
    }
};

QTEST_GUILESS_MAIN(TstCastPlayer)
#include "tst_cast_player.moc"
