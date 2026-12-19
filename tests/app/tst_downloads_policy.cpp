// SPDX-License-Identifier: MIT
// DownloadsController: the Wi-Fi-only policy over a (fake) network monitor, the device storage numbers, the persisted
// wifiOnly setting, and the model roles the phone's Downloads page reads. No network but a local file server.
#include "download_source.h"
#include "downloads_controller.h"
#include "mock_http.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
class FakeSource : public IDownloadSource {
public:
    QMap<QString, DownloadPlan> plans;
    void requestPlan(const QString &id) override
    {
        QTimer::singleShot(0, this, [this, id] {
            if (plans.contains(id)) emit planReady(plans.value(id));
            else emit planFailed(id, "no such book");
        });
    }
    void authorize(QNetworkRequest &) const override {}
};
}

class TstDownloadsPolicy : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
    MockHttp http;
    FakeSource src;
    QByteArray body = MockHttp::pattern(200 * 1024, 3);
    int seq = 0;

    QString book()
    {
        const QString id = "b" + QString::number(++seq);
        http.routes[("/" + id + "/t.mp3").toLatin1()].body = body;
        DownloadPlan p;
        p.bookId = id; p.title = "Title " + id; p.author = "Author";
        PlanTrack t;
        t.track.index = 1; t.track.durationSec = 100; t.track.mime = "audio/mpeg";
        t.track.url = QUrl(http.base() + "/" + id + "/t.mp3");
        t.sizeBytes = body.size(); t.fileName = "Part 1.mp3";
        p.tracks.push_back(t);
        src.plans[id] = p;
        return id;
    }
    static bool waitFor(std::function<bool()> c, int ms = 15000) { QElapsedTimer t; t.start(); while (!c() && t.elapsed() < ms) QTest::qWait(10); return c(); }

    struct Rig {
        QSettings settings;
        DownloadManager mgr;
        UnmeteredNetworkMonitor net;
        DownloadsController ctl;
        Rig(FakeSource *s, const QString &dir, const QString &ini)
            : settings(ini, QSettings::IniFormat), mgr(s, dir), ctl(&mgr, nullptr, nullptr, &settings)
        {
            mgr.setMinFreeBytes(0);
            ctl.setNetworkMonitor(&net);
        }
    };

private slots:
    void initTestCase() { QVERIFY(tmp.isValid()); }

    void unmeteredNetworkDownloadsAtOnce()
    {
        Rig r(&src, tmp.filePath("r1"), tmp.filePath("r1.ini"));
        QVERIFY(r.ctl.wifiOnly());                         // on by default
        const QString id = book();
        r.ctl.download(id);
        QVERIFY(waitFor([&] { return r.ctl.stateOf(id) == "done"; }));
        QVERIFY(!r.ctl.waitingForWifi());
    }

    void meteredNetworkHoldsDownloadsUntilWifi()
    {
        Rig r(&src, tmp.filePath("r2"), tmp.filePath("r2.ini"));
        r.net.setMetered(true);
        QSignalSpy waiting(&r.ctl, &DownloadsController::waitingForWifiChanged);
        const QString id = book();
        r.ctl.download(id);
        QTRY_VERIFY(r.ctl.waitingForWifi());
        QCOMPARE(waiting.count(), 1);
        QTest::qWait(300);
        QCOMPARE(r.ctl.stateOf(id), QStringLiteral("queued"));      // the page shows "Waiting for Wi-Fi" for queued rows
        QCOMPARE(r.mgr.info(id).bytesDone, qint64(0));
        QCOMPARE(r.ctl.activeCount(), 1);
        r.net.setMetered(false);                                    // Wi-Fi arrives
        QVERIFY(waitFor([&] { return r.ctl.stateOf(id) == "done"; }));
        QVERIFY(!r.ctl.waitingForWifi());
        QCOMPARE(waiting.count(), 2);
    }

    void switchingOffWifiOnlyReleasesTheHold()
    {
        Rig r(&src, tmp.filePath("r3"), tmp.filePath("r3.ini"));
        r.net.setMetered(true);
        const QString id = book();
        r.ctl.download(id);
        QTRY_VERIFY(r.ctl.waitingForWifi());
        QSignalSpy changed(&r.ctl, &DownloadsController::wifiOnlyChanged);
        r.ctl.setWifiOnly(false);
        r.ctl.setWifiOnly(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(waitFor([&] { return r.ctl.stateOf(id) == "done"; }));   // allowed on mobile data now
        QVERIFY(!r.ctl.waitingForWifi());
        r.settings.sync();
        QCOMPARE(r.settings.value("downloads/wifiOnly").toBool(), false);   // persisted
    }

    void goingMeteredMidDownloadPausesIt()
    {
        Rig r(&src, tmp.filePath("r4"), tmp.filePath("r4.ini"));
        const QString id = book();
        http.routes[("/" + id + "/t.mp3").toLatin1()].bytesPerTick = 2048;
        r.ctl.download(id);
        QVERIFY(waitFor([&] { return r.mgr.info(id).bytesDone > 20 * 1024; }));
        r.net.setMetered(true);
        QVERIFY(r.ctl.waitingForWifi());
        QCOMPARE(r.ctl.stateOf(id), QStringLiteral("queued"));
        const qint64 at = r.mgr.info(id).bytesDone;
        QTest::qWait(200);
        QCOMPARE(r.mgr.info(id).bytesDone, at);
        http.routes[("/" + id + "/t.mp3").toLatin1()].bytesPerTick = 0;
        r.net.setMetered(false);
        QVERIFY(waitFor([&] { return r.ctl.stateOf(id) == "done"; }));
    }

    void wifiOnlySettingIsRestored()
    {
        const QString ini = tmp.filePath("r5.ini");
        {
            Rig r(&src, tmp.filePath("r5"), ini);
            r.ctl.setWifiOnly(false);
        }
        Rig again(&src, tmp.filePath("r5"), ini);
        QVERIFY(!again.ctl.wifiOnly());
    }

    void storageNumbersAndModelRoles()
    {
        Rig r(&src, tmp.filePath("r6"), tmp.filePath("r6.ini"));
        QVERIFY(r.ctl.deviceBytes() > 0);
        QVERIFY(r.ctl.freeBytes() > 0 && r.ctl.freeBytes() <= r.ctl.deviceBytes());
        const QString id = book();
        const int rev = r.ctl.revision();
        r.ctl.download(id);
        QVERIFY(waitFor([&] { return r.ctl.stateOf(id) == "done"; }));
        QVERIFY(r.ctl.revision() > rev);
        QCOMPARE(r.ctl.model()->rowCount(), 1);
        const QHash<int, QByteArray> roles = r.ctl.model()->roleNames();
        for (const char *n : {"bookId", "title", "progress", "sizeBytes", "status", "isEbook"}) QVERIFY2(roles.values().contains(n), n);
        const QModelIndex ix = r.ctl.model()->index(0, 0);
        QCOMPARE(r.ctl.model()->data(ix, roles.key("bookId")).toString(), id);
        QCOMPARE(r.ctl.model()->data(ix, roles.key("progress")).toDouble(), 1.0);
        QCOMPARE(r.ctl.model()->data(ix, roles.key("sizeBytes")).toDouble(), double(body.size()));
        QCOMPARE(r.ctl.totalBytes(), double(body.size()));
    }
};

QTEST_GUILESS_MAIN(TstDownloadsPolicy)
#include "tst_downloads_policy.moc"
