// SPDX-License-Identifier: MIT
// MPRIS2 over the real session bus (skips without one). Drives the service as a
// D-Bus client the way playerctl / the desktop shell would.
#include "fakes.h"
#include "mediafixture.h"
#include "platform/mediasessionbridge.h"
#include "platform/mpris.h"
#include "playercontroller.h"
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QtTest>

using namespace abp;
using namespace abptest;

class TstMpris : public QObject {
    Q_OBJECT
    FakeBackend *be = nullptr;
    FakeOutput *out = nullptr;
    PlayerController *pc = nullptr;
    MprisMediaSession *mpris = nullptr;
    MediaSessionBridge *bridge = nullptr;

    QDBusMessage call(const QString &iface, const QString &method, const QVariantList &args = {})
    {
        QDBusMessage m = QDBusMessage::createMethodCall(mpris->serviceName(), QStringLiteral("/org/mpris/MediaPlayer2"), iface, method);
        m.setArguments(args);
        QDBusPendingCallWatcher w(QDBusConnection::sessionBus().asyncCall(m, 5000));
        QSignalSpy spy(&w, &QDBusPendingCallWatcher::finished);
        spy.wait(5000);
        return w.reply();
    }
    QVariant prop(const QString &name, const QString &iface = QStringLiteral("org.mpris.MediaPlayer2.Player"))
    {
        const QDBusMessage r = call(QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Get"), {iface, name});
        if (r.type() != QDBusMessage::ReplyMessage) return {};
        return r.arguments().value(0).value<QDBusVariant>().variant();
    }
    void player(const QString &method, const QVariantList &args = {})
    {
        call(QStringLiteral("org.mpris.MediaPlayer2.Player"), method, args);
    }

private slots:
    void initTestCase()
    {
        if (!QDBusConnection::sessionBus().isConnected()) { abptest::g_wholeBinarySkipped = true; QSKIP("no D-Bus session bus"); }
        be = new FakeBackend(this);
        out = new FakeOutput(this);
        for (int i = 0; i < 2; ++i) out->durations[QUrl(QStringLiteral("http://x/%1").arg(i))] = 600000;
        PlayerController::Options o;
        o.tickIntervalMs = 0;
        pc = new PlayerController(be, out, o, this);
        mpris = new MprisMediaSession(QStringLiteral("test%1").arg(QCoreApplication::applicationPid()), this);
        bridge = new MediaSessionBridge(pc, mpris, this);
        QVERIFY(mpris->start());

        PlaybackSession s;
        s.sessionId = "s"; s.bookId = "b"; s.title = "Title"; s.author = "Auth"; s.durationSec = 1200;
        s.coverUrl = QUrl(QStringLiteral("http://srv/api/items/b/cover?token=SECRET"));
        s.tracks = {{0, 0, 600, QUrl(QStringLiteral("http://x/0")), ""}, {1, 600, 600, QUrl(QStringLiteral("http://x/1")), ""}};
        s.chapters = {{0, "Ch1", 0, 300}, {1, "Ch2", 300, 1200}};
        pc->loadBook(QStringLiteral("b"));
        emit be->sessionStarted(s);
    }

    void cleanupTestCase() { delete bridge; delete mpris; }

    void rootAndStatus()
    {
        QCOMPARE(prop(QStringLiteral("Identity"), QStringLiteral("org.mpris.MediaPlayer2")).toString(), QStringLiteral("Oriel"));
        QCOMPARE(prop(QStringLiteral("PlaybackStatus")).toString(), QStringLiteral("Playing"));
        QCOMPARE(prop(QStringLiteral("Rate")).toDouble(), 1.0);
        QCOMPARE(prop(QStringLiteral("CanGoNext")).toBool(), true);
        QCOMPARE(prop(QStringLiteral("CanControl")).toBool(), true);
    }

    void metadata()
    {
        const QVariantMap m = qdbus_cast<QVariantMap>(prop(QStringLiteral("Metadata")).value<QDBusArgument>());
        QCOMPARE(m.value("xesam:title").toString(), QStringLiteral("Ch1"));
        QCOMPARE(m.value("xesam:album").toString(), QStringLiteral("Title"));
        QCOMPARE(m.value("xesam:artist").toStringList(), QStringList{"Auth"});
        QCOMPARE(m.value("mpris:length").toLongLong(), qlonglong(1200000000));
        QVERIFY(m.contains("mpris:trackid"));
        // the token-bearing cover url must never be published on the bus
        QVERIFY(!m.contains("mpris:artUrl"));
    }

    void artUrlPolicy()
    {
        QVERIFY(!MediaSessionBridge::isSafeArtUrl(QUrl("http://h/c?token=abc")));
        QVERIFY(!MediaSessionBridge::isSafeArtUrl(QUrl("http://h/c?apiKey=abc")));
        QVERIFY(!MediaSessionBridge::isSafeArtUrl(QUrl("http://u:p@h/c")));
        QVERIFY(!MediaSessionBridge::isSafeArtUrl(QUrl("ftp://h/c")));
        QVERIFY(MediaSessionBridge::isSafeArtUrl(QUrl("http://h/c.jpg")));
        QVERIFY(MediaSessionBridge::isSafeArtUrl(QUrl::fromLocalFile("/tmp/c.jpg")));
        bridge->setArtUrlResolver([](const QUrl &) { return QUrl::fromLocalFile(QStringLiteral("/tmp/cover.jpg")); });
        const QVariantMap m = qdbus_cast<QVariantMap>(prop(QStringLiteral("Metadata")).value<QDBusArgument>());
        QCOMPARE(m.value("mpris:artUrl").toString(), QStringLiteral("file:///tmp/cover.jpg"));
        bridge->setArtUrlResolver(nullptr);
    }

    void commands()
    {
        player("PlayPause");
        QVERIFY(!pc->playing());
        QCOMPARE(prop(QStringLiteral("PlaybackStatus")).toString(), QStringLiteral("Paused"));
        player("Play");
        QVERIFY(pc->playing());
        player("Pause");
        QVERIFY(!pc->playing());

        player("Next");
        QCOMPARE(pc->chapterIndex(), 1);
        QCOMPARE(pc->positionSec(), 300.0);
        QCOMPARE(prop(QStringLiteral("CanGoNext")).toBool(), false);
        QCOMPARE(prop(QStringLiteral("Position")).toLongLong(), qlonglong(300000000));
        player("Seek", {qlonglong(30000000)});    // +30 s
        QCOMPARE(pc->positionSec(), 330.0);
        player("Previous");
        QCOMPARE(pc->positionSec(), 300.0);       // >3 s in: restarts the chapter
        QCOMPARE(pc->chapterIndex(), 1);
        player("Seek", {qlonglong(30000000)});
        QCOMPARE(pc->positionSec(), 330.0);
        player("Seek", {qlonglong(-10000000)});
        QCOMPARE(pc->positionSec(), 320.0);
    }

    void setPositionChecksTrackId()
    {
        player("SetPosition", {QVariant::fromValue(QDBusObjectPath("/wrong")), qlonglong(100000000)});
        QVERIFY(pc->positionSec() != 100.0);
        player("SetPosition", {QVariant::fromValue(MprisMediaSession::trackPath()), qlonglong(100000000)});
        QCOMPARE(pc->positionSec(), 100.0);
        QCOMPARE(pc->chapterIndex(), 0);
    }

    void rateIsPublished()
    {
        pc->setRate(1.5);
        QCOMPARE(prop(QStringLiteral("Rate")).toDouble(), 1.5);
    }

    void volumeIsPublishedAndWritable()
    {
        pc->setVolume(0.4);
        QCOMPARE(prop(QStringLiteral("Volume")).toDouble(), 0.4);
        pc->setMuted(true);
        QCOMPARE(prop(QStringLiteral("Volume")).toDouble(), 0.0);   // muted reads as 0
        pc->setMuted(false);
        // a shell applet sets Volume through org.freedesktop.DBus.Properties.Set
        call(QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"),
             {QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Volume"),
              QVariant::fromValue(QDBusVariant(0.75))});
        QCOMPARE(pc->volume(), 0.75);
        QCOMPARE(prop(QStringLiteral("Volume")).toDouble(), 0.75);
        call(QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("Set"),
             {QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("Volume"),
              QVariant::fromValue(QDBusVariant(3.0))});
        QCOMPARE(pc->volume(), 1.0);               // clamped
    }

    void stoppedWhenBookClosed()
    {
        pc->stop();
        QCOMPARE(prop(QStringLiteral("PlaybackStatus")).toString(), QStringLiteral("Stopped"));
        QCOMPARE(prop(QStringLiteral("CanPlay")).toBool(), false);
    }
};

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TstMpris tc;
    return abptest::runSkipAware(&tc, argc, argv);
}
#include "tst_mpris.moc"
