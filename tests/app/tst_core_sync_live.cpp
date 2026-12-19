// SPDX-License-Identifier: MIT
// LIVE, opt-in: ABP_LIVE_SERVER=http://host:port ABP_LIVE_USER=name ABP_LIVE_TOKEN_FILE=/path/to/token. Signs a throwaway core in
// (in-memory token, temp data dir), then plays "the laptop" with a second plain HTTP client: PATCH /api/me/progress/<id> on a book
// the user has never started, and times how long the socket event takes to land in the core's store and library model. Deletes the
// progress row it created. Never touches a book that already has a progress row. The token is read from the file and never printed.
#include "oriel_core.h"
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>
#include "audio_sync.h"
#include "fakes.h"

using namespace abp;

namespace {
struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};
}

class TstCoreSyncLive : public QObject {
    Q_OBJECT
    QString server, user, token;
    QNetworkAccessManager nam;

    // returns {status, json}
    QPair<int, QJsonDocument> call(const QByteArray &verb, const QString &path, const QJsonObject *body = nullptr)
    {
        QNetworkRequest req(QUrl(server + path));
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        QByteArray payload = body ? QJsonDocument(*body).toJson(QJsonDocument::Compact) : QByteArray();
        QNetworkReply *r = verb == "GET" ? nam.get(req) : nam.sendCustomRequest(req, verb, payload);
        QEventLoop loop;
        connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto doc = QJsonDocument::fromJson(r->readAll());
        r->deleteLater();
        return {st, doc};
    }

private slots:
    void initTestCase()
    {
        server = qEnvironmentVariable("ABP_LIVE_SERVER");
        user = qEnvironmentVariable("ABP_LIVE_USER");
        QFile f(qEnvironmentVariable("ABP_LIVE_TOKEN_FILE"));
        if (server.isEmpty() || user.isEmpty() || !f.open(QIODevice::ReadOnly)) QSKIP("set ABP_LIVE_SERVER, ABP_LIVE_USER and ABP_LIVE_TOKEN_FILE to run");
        token = QString::fromUtf8(f.readAll()).trimmed();
    }

    void aPatchFromAnotherClientLandsInTheCoreQuickly()
    {
        QTemporaryDir dir;
        MemoryStore store;
        store.tokens.insert(user + QLatin1Char('@') + server, token);
        QSettings ss(dir.filePath("session.ini"), QSettings::IniFormat);
        ss.setValue("server/url", server);
        ss.setValue("server/username", user);
        QSettings app(dir.filePath("app.ini"), QSettings::IniFormat);
        abptest::FakeOutput out;
        CoreOptions o;
        o.output = &out; o.tokenStore = &store; o.settings = &app; o.sessionSettings = &ss;
        o.downloadsDir = dir.filePath("data"); o.coversDir = dir.filePath("covers");
        o.mediaSession = false; o.persistCatalog = false; o.watchNetwork = false;
        o.player.tickIntervalMs = 0;
        OrielCore core(o);
        core.session()->restore();
        QTRY_VERIFY_WITH_TIMEOUT(core.session()->loggedIn(), 15000);
        QTRY_VERIFY_WITH_TIMEOUT(core.library()->totalCount() > 0, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(core.realtime()->isOnline(), 10000);

        // a book nobody started: no progress row at all
        QString book;
        double dur = 0;
        for (const BookSummary &b : core.library()->allBooks()) {
            if (!b.hasAudio || b.durationSec < 3000 || b.lastUpdate != 0 || b.progress != 0) continue;
            if (call("GET", "/api/me/progress/" + b.bookId).first == 404) { book = b.bookId; dur = b.durationSec; break; }
        }
        if (book.isEmpty()) QSKIP("no unstarted book to test with");
        qInfo("live: using an unstarted book (%.0f s long)", dur);

        auto cleanup = [&] {
            const auto g = call("GET", "/api/me/progress/" + book);
            if (g.first == 200) {
                const QString rowId = g.second.object().value("id").toString();
                if (!rowId.isEmpty()) qInfo("live: cleanup DELETE progress row -> HTTP %d", call("DELETE", "/api/me/progress/" + rowId).first);
            }
            QVERIFY(call("GET", "/api/me/progress/" + book).first == 404);
        };

        QList<qint64> latencies;
        for (double sec : {1234.0, 2345.0, 2900.0}) {
            QJsonObject body{{"currentTime", sec}, {"progress", sec / dur}, {"duration", dur}};
            QElapsedTimer t;
            t.start();
            const auto r = call("PATCH", "/api/me/progress/" + book, &body);
            const qint64 httpMs = t.elapsed();
            QVERIFY2(r.first == 200, qPrintable(QString::number(r.first)));
            auto landed = [&] { return std::abs(core.audioSync()->store()->get(book).positionSec - sec) < 1.0; };
            while (!landed() && t.elapsed() < 6000) QTest::qWait(5);
            const bool ok = landed();
            qInfo("live: PATCH %.0f s -> HTTP answered after %lld ms, applied in the core after %lld ms (%s)", sec, httpMs, t.elapsed(), ok ? "ok" : "NOT APPLIED");
            if (!ok) { cleanup(); QFAIL("the socket event was not applied within 6 s"); }
            latencies << t.elapsed();
            QVERIFY(!core.audioSync()->store()->get(book).dirty);
            for (const BookSummary &b : core.library()->allBooks()) if (b.bookId == book) QVERIFY(std::abs(b.progress - sec / dur) < 0.001);
        }
        // The way the laptop really reports: a playback session (play, sync while listening, close on pause or quit). The server
        // answers these with user_item_progress_updated. Its listening-session record is deleted again afterwards.
        {
            QJsonObject play{{"deviceInfo", QJsonObject{{"deviceId", "oriel-live-test"}, {"clientName", "Oriel live test"}}}, {"forceDirectPlay", true},
                             {"mediaPlayer", "oriel-live-test"}, {"supportedMimeTypes", QJsonArray{"audio/mpeg", "audio/mp4", "audio/flac"}}};
            const auto pr = call("POST", "/api/items/" + book + "/play", &play);
            QVERIFY(pr.first == 200);
            const QString sid = pr.second.object().value("id").toString();
            for (auto step : {std::pair<const char *, double>{"sync", 3500.0}, {"close", 3650.0}}) {
                QJsonObject body{{"currentTime", step.second}, {"timeListened", 0}, {"duration", dur}};
                QElapsedTimer t;
                t.start();
                const auto r = call("POST", "/api/session/" + sid + "/" + QString::fromLatin1(step.first), &body);
                auto landed = [&] { return std::abs(core.audioSync()->store()->get(book).positionSec - step.second) < 1.0; };
                while (!landed() && t.elapsed() < 6000) QTest::qWait(5);
                qInfo("live: session %s %.0f s -> HTTP %d, applied in the core after %lld ms (%s)", step.first, step.second, r.first, t.elapsed(), landed() ? "ok" : "NOT APPLIED");
                if (!landed()) { call("DELETE", "/api/sessions/" + sid); cleanup(); QFAIL("session event not applied within 6 s"); }
                latencies << t.elapsed();
            }
            qInfo("live: removed the test listening session -> HTTP %d", call("DELETE", "/api/sessions/" + sid).first);
        }
        cleanup();
        // the delete sends no position event we need; the core simply keeps the last adopted value locally
        qint64 worst = 0;
        for (qint64 l : latencies) worst = std::max(worst, l);
        qInfo("live: worst PATCH-to-applied latency %lld ms", worst);
        QVERIFY(worst < 2500);
    }
};

QTEST_GUILESS_MAIN(TstCoreSyncLive)
#include "tst_core_sync_live.moc"
