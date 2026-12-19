// SPDX-License-Identifier: MIT
// LIVE, opt-in, writes to the real user's progress and puts it back: continue between listening and reading against a real
// Audiobookshelf and BookBridge, on a title that has an audiobook, an ebook and a word map.
//
//   ABP_LIVE_SERVER=http://host:13378 ABP_LIVE_USER=name ABP_LIVE_TOKEN_FILE=/path/token      (the token is read, never printed)
//   ABP_LIVE_BB_URL=http://host:5758/koreader ABP_LIVE_BB_USER=name ABP_LIVE_BB_PW=...         (BookBridge, for the word map)
//   ABP_LIVE_AUDIO_ID=<audiobook item> ABP_LIVE_EBOOK_ID=<ebook item> ABP_LIVE_SAVE=/path/saved-rows.json
//
// Before anything is written the two progress rows are read and saved to ABP_LIVE_SAVE; at the end (also when a check fails) the
// audio row gets its saved currentTime / progress / isFinished back and an ebook row that did not exist is deleted. The server's own
// `lastUpdate` cannot be restored (it is set by the server on every write).
#include "audio_sync.h"
#include "cross_format_service.h"
#include "fakes.h"
#include "oriel_core.h"
#include "position_converter.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

namespace {
struct MemoryStore : ITokenStore {
    QHash<QString, QString> tokens;
    void read(const QString &a, std::function<void(const QString &, const QString &)> cb) override { cb(tokens.value(a), {}); }
    void write(const QString &a, const QString &t, std::function<void(const QString &)> cb) override { tokens.insert(a, t); cb({}); }
    void remove(const QString &a, std::function<void(const QString &)> cb) override { tokens.remove(a); cb({}); }
};
}

class TstContinueLive : public QObject {
    Q_OBJECT
    QString server, user, token, audioId, ebookId, savePath;
    QNetworkAccessManager nam;
    QJsonObject savedAudio, savedEbook;
    bool audioExisted = false, ebookExisted = false, saved = false;
    double mine = -1;                       // the audio position this test last wrote

    QPair<int, QJsonDocument> call(const QByteArray &verb, const QString &path, const QJsonObject *body = nullptr)
    {
        QNetworkRequest req(QUrl(server + path));
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        const QByteArray payload = body ? QJsonDocument(*body).toJson(QJsonDocument::Compact) : QByteArray();
        QNetworkReply *r = verb == "GET" ? nam.get(req) : nam.sendCustomRequest(req, verb, payload);
        QEventLoop loop;
        connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const int st = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto doc = QJsonDocument::fromJson(r->readAll());
        r->deleteLater();
        return {st, doc};
    }
    QJsonObject row(const QString &id, bool *exists)
    {
        const auto r = call("GET", "/api/me/progress/" + id);
        *exists = r.first == 200;
        return *exists ? r.second.object() : QJsonObject();
    }

private slots:
    void initTestCase()
    {
        server = qEnvironmentVariable("ABP_LIVE_SERVER");
        user = qEnvironmentVariable("ABP_LIVE_USER");
        audioId = qEnvironmentVariable("ABP_LIVE_AUDIO_ID");
        ebookId = qEnvironmentVariable("ABP_LIVE_EBOOK_ID");
        savePath = qEnvironmentVariable("ABP_LIVE_SAVE");
        QFile f(qEnvironmentVariable("ABP_LIVE_TOKEN_FILE"));
        if (server.isEmpty() || user.isEmpty() || audioId.isEmpty() || ebookId.isEmpty() || savePath.isEmpty() || qEnvironmentVariableIsEmpty("ABP_LIVE_BB_URL")
            || !f.open(QIODevice::ReadOnly))
            QSKIP("set ABP_LIVE_SERVER/USER/TOKEN_FILE/BB_URL/BB_USER/BB_PW/AUDIO_ID/EBOOK_ID/SAVE to run");
        token = QString::fromUtf8(f.readAll()).trimmed();
        savedAudio = row(audioId, &audioExisted);
        savedEbook = row(ebookId, &ebookExisted);
        QFile out(savePath);
        QVERIFY(out.open(QIODevice::WriteOnly));
        out.write(QJsonDocument(QJsonObject{{"audio", savedAudio}, {"audioExisted", audioExisted}, {"ebook", savedEbook}, {"ebookExisted", ebookExisted}}).toJson());
        out.close();
        saved = true;
        qInfo("live: saved rows (audio existed=%d currentTime=%.3f lastUpdate=%lld; ebook existed=%d)", int(audioExisted), savedAudio.value("currentTime").toDouble(),
              static_cast<long long>(savedAudio.value("lastUpdate").toDouble()), int(ebookExisted));
    }

    void cleanupTestCase()
    {
        if (!saved) return;
        // put the rows back, but never overwrite a position another device wrote meanwhile (only what this test wrote is undone)
        bool aex = false;
        const QJsonObject aNow = row(audioId, &aex);
        const bool stillMine = aex && qAbs(aNow.value("currentTime").toDouble() - mine) < 0.5;
        if (audioExisted && stillMine) {
            QJsonObject b{{"currentTime", savedAudio.value("currentTime")}, {"progress", savedAudio.value("progress")}, {"isFinished", savedAudio.value("isFinished")},
                          {"duration", savedAudio.value("duration")}};
            const auto r = call("PATCH", "/api/me/progress/" + audioId, &b);
            qInfo("live: restored the audio row (HTTP %d)", r.first);
        } else if (!audioExisted && stillMine) {
            const auto r = call("DELETE", "/api/me/progress/" + aNow.value("id").toString());
            qInfo("live: deleted the audio row this test created (HTTP %d)", r.first);
        } else if (aex) {
            qInfo("live: the audio row is not what this test wrote (another device moved it): left alone");
        }
        bool exists = false;
        const QJsonObject now = row(ebookId, &exists);
        if (!ebookExisted && exists) {
            const auto r = call("DELETE", "/api/me/progress/" + now.value("id").toString());
            qInfo("live: deleted the ebook row this test created (HTTP %d)", r.first);
        } else if (ebookExisted) {
            QJsonObject b{{"ebookLocation", savedEbook.value("ebookLocation")}, {"ebookProgress", savedEbook.value("ebookProgress")}, {"isFinished", savedEbook.value("isFinished")}};
            const auto r = call("PATCH", "/api/me/progress/" + ebookId, &b);
            qInfo("live: restored the ebook row (HTTP %d)", r.first);
        }
        const QJsonObject a2 = row(audioId, &exists);
        qInfo("live: audio row exists now=%d (saved: %d) currentTime=%.3f progress=%.6f finished=%d (saved %.3f / %.6f / %d)", int(exists), int(audioExisted),
              a2.value("currentTime").toDouble(), a2.value("progress").toDouble(), int(a2.value("isFinished").toBool()), savedAudio.value("currentTime").toDouble(),
              savedAudio.value("progress").toDouble(), int(savedAudio.value("isFinished").toBool()));
    }

    void bothDirectionsAgainstTheRealServer()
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
        o.mediaSession = false; o.persistCatalog = false; o.watchNetwork = false; o.realtime = false;
        o.player.tickIntervalMs = 0;
        o.player.autoPlayOnLoad = false;
        OrielCore core(o);
        core.session()->restore();
        QTRY_VERIFY_WITH_TIMEOUT(core.session()->loggedIn(), 20000);
        QTRY_VERIFY_WITH_TIMEOUT(core.library()->totalCount() > 0, 30000);
        // the title as the app would merge it
        QVector<BookSummary> all = core.library()->allBooks();
        int ai = -1;
        for (int i = 0; i < all.size(); ++i) if (all[i].bookId == audioId) ai = i;
        QVERIFY2(ai >= 0, "the audiobook is in the library");
        all[ai].ebookItemId = ebookId;
        all[ai].ebookFormat = QStringLiteral("epub");
        core.library()->setBooks(all);
        const double duration = all[ai].durationSec;
        qInfo("live: title '%s', %.0f s", qPrintable(all[ai].title), duration);

        PositionConverter conv;
        conv.client()->configure(QUrl(qEnvironmentVariable("ABP_LIVE_BB_URL")), qEnvironmentVariable("ABP_LIVE_BB_USER"), qEnvironmentVariable("ABP_LIVE_BB_PW"));
        conv.client()->setCacheDir(dir.filePath("bb"));
        QSignalSpy conv1(&conv, &PositionConverter::converted);

        // ---- 0. the user listened to 3000 s (a row that did not exist is created and deleted again at the end)
        mine = 3000.0;
        QJsonObject first{{"currentTime", 3000.0}, {"progress", 3000.0 / duration}, {"duration", duration}};
        QCOMPARE(call("PATCH", "/api/me/progress/" + audioId, &first).first, 200);
        QTest::qWait(32000);                                            // moves closer than 30 s count as "at the same time"

        // ---- 1. the user read last: PATCH an ebook position (a place the converter derives from 20000 s of audio)
        conv.toText("t-seed", audioId, 20000.0);
        QTRY_COMPARE_WITH_TIMEOUT(conv1.count(), 1, 120000);
        const QVariantMap seed = conv1.at(0).at(1).toMap();
        QVERIFY2(seed.value("ok").toBool(), qPrintable(seed.value("reason").toString()));
        const QString cfi = seed.value("cfi").toString();
        qInfo("live: 20000 s -> %s (%s)", qPrintable(cfi), qPrintable(seed.value("chapter").toString()));
        QJsonObject eb{{"ebookLocation", cfi}, {"ebookProgress", 20000.0 / duration}};
        QCOMPARE(call("PATCH", "/api/me/progress/" + ebookId, &eb).first, 200);
        QSignalSpy pulled(core.client(), &AbsClient::progressPulled);
        core.catchUp("live");
        QTRY_VERIFY_WITH_TIMEOUT(pulled.count() >= 1, 20000);
        CrossResult r = core.cross()->resolveNow(audioId);
        qInfo("live: resolve -> winner=%s convert=%d margin=%lld ms reason=%s", qPrintable(formatName(r.winner)), int(r.convert), static_cast<long long>(r.marginMs), qPrintable(r.reason));
        QCOMPARE(r.winner, Format::Ebook);
        QVERIFY(r.convert);
        QVERIFY2(r.marginMs > 30000, "the reading is more than 30 s newer than the listening");
        QCOMPARE(r.ebookLocation, cfi);
        // the conversion the Listen button would do
        conv.toAudio("t-back", audioId, r.ebookLocation);
        QTRY_COMPARE_WITH_TIMEOUT(conv1.count(), 2, 60000);
        const QVariantMap back = conv1.at(1).at(1).toMap();
        QVERIFY2(back.value("ok").toBool(), qPrintable(back.value("reason").toString()));
        const double sec = back.value("sec").toDouble();
        qInfo("live: ebook position -> %.1f s", sec);
        QVERIFY2(qAbs(sec - 20000.0) < 30.0, "the round trip lands within 30 s of where it started");

        // park the real book there: paused, silent
        const double own = 3000.0;                                     // what the server holds for the audio now
        core.player()->loadBookParked(audioId);
        QTRY_VERIFY_WITH_TIMEOUT(core.player()->hasBook(), 30000);
        QVERIFY(!core.player()->playing());
        QVERIFY2(qAbs(core.player()->positionSec() - own) < 2.0, "the book opens at the server's audio position");
        QVERIFY(core.player()->adoptPosition(sec));
        QVERIFY(qAbs(core.player()->positionSec() - sec) < 1.0);
        core.player()->stop();                                         // closes the session: it must report the old position
        QTest::qWait(1500);
        bool ex = false;
        const QJsonObject a1 = row(audioId, &ex);
        qInfo("live: after the adoption and a close, the server's audio position is %.3f (was %.3f)", a1.value("currentTime").toDouble(), own);
        QVERIFY2(qAbs(a1.value("currentTime").toDouble() - own) < 1.0, "nothing of the adoption reached the server");

        // ---- 2. the user listened last: PATCH the audio position, ask again
        QTest::qWait(32000);
        mine = 12345.6;
        QJsonObject au{{"currentTime", 12345.6}, {"progress", 12345.6 / duration}};
        QCOMPARE(call("PATCH", "/api/me/progress/" + audioId, &au).first, 200);
        QSignalSpy pulled2(core.client(), &AbsClient::progressPulled);
        core.catchUp("live");
        QTRY_VERIFY_WITH_TIMEOUT(pulled2.count() >= 1, 20000);
        r = core.cross()->resolveNow(audioId);
        qInfo("live: resolve -> winner=%s convert=%d margin=%lld ms reason=%s audioSec=%.1f", qPrintable(formatName(r.winner)), int(r.convert), static_cast<long long>(r.marginMs),
              qPrintable(r.reason), r.audioSec);
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(r.convert);
        QVERIFY(qAbs(r.audioSec - 12345.6) < 1.0);
        conv.toText("t-read", audioId, r.audioSec);
        QTRY_COMPARE_WITH_TIMEOUT(conv1.count(), 3, 60000);
        const QVariantMap rd = conv1.at(2).at(1).toMap();
        QVERIFY2(rd.value("ok").toBool(), qPrintable(rd.value("reason").toString()));
        qInfo("live: 12345.6 s -> %s (%s)", qPrintable(rd.value("cfi").toString()), qPrintable(rd.value("chapter").toString()));
        QVERIFY(cfi != rd.value("cfi").toString());

        // an unrelated bump of the ebook row (same place, newer lastUpdate) does not win
        QTest::qWait(32000);
        QJsonObject same{{"ebookLocation", cfi}, {"ebookProgress", 20000.0 / duration}};
        QCOMPARE(call("PATCH", "/api/me/progress/" + ebookId, &same).first, 200);
        QSignalSpy pulled3(core.client(), &AbsClient::progressPulled);
        core.catchUp("live");
        QTRY_VERIFY_WITH_TIMEOUT(pulled3.count() >= 1, 20000);
        r = core.cross()->resolveNow(audioId);
        qInfo("live: after the ebook row was touched without moving: winner=%s reason=%s", qPrintable(formatName(r.winner)), qPrintable(r.reason));
        QCOMPARE(r.winner, Format::Audio);
    }

    // The title the user is listening to right now is only read, never written: its live position, through the real word map and back.
    void aTitleBeingListenedToIsOnlyRead()
    {
        const QString id = qEnvironmentVariable("ABP_LIVE_READONLY_AUDIO");
        if (id.isEmpty()) QSKIP("ABP_LIVE_READONLY_AUDIO not set");
        bool ex = false;
        const QJsonObject a = row(id, &ex);
        QVERIFY(ex);
        const double sec = a.value("currentTime").toDouble();
        QTemporaryDir dir;
        PositionConverter conv;
        conv.client()->configure(QUrl(qEnvironmentVariable("ABP_LIVE_BB_URL")), qEnvironmentVariable("ABP_LIVE_BB_USER"), qEnvironmentVariable("ABP_LIVE_BB_PW"));
        conv.client()->setCacheDir(dir.filePath("bb"));
        QSignalSpy got(&conv, &PositionConverter::converted);
        conv.toText("r1", id, sec);
        QTRY_COMPARE_WITH_TIMEOUT(got.count(), 1, 120000);
        const QVariantMap t = got.at(0).at(1).toMap();
        QVERIFY2(t.value("ok").toBool(), qPrintable(t.value("reason").toString()));
        qInfo("live (read only): %.1f s -> %s (%s), spine %d offset %d", sec, qPrintable(t.value("cfi").toString()), qPrintable(t.value("chapter").toString()),
              t.value("spine").toInt(), t.value("offset").toInt());
        conv.toAudio("r2", id, t.value("cfi").toString());
        QTRY_COMPARE_WITH_TIMEOUT(got.count(), 2, 60000);
        const QVariantMap b = got.at(1).at(1).toMap();
        QVERIFY(b.value("ok").toBool());
        qInfo("live (read only): and back: %.1f s (started at %.1f)", b.value("sec").toDouble(), sec);
        QVERIFY(qAbs(b.value("sec").toDouble() - sec) < 30.0);
        // the first and last minutes of the book (no narration of the text there?) are answered one way or the other, never wrongly
        for (double probe : {5.0, 54700.0}) {
            const int before = got.count();
            conv.toText("e", id, probe);
            QTRY_COMPARE_WITH_TIMEOUT(got.count(), before + 1, 30000);
            const QVariantMap e = got.last().at(1).toMap();
            qInfo("live (read only): %.0f s -> ok=%d %s", probe, int(e.value("ok").toBool()), qPrintable(e.value("reason").toString()));
        }
    }
};

QTEST_MAIN(TstContinueLive)
#include "tst_continue_live.moc"
