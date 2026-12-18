// SPDX-License-Identifier: MIT
// Live check of the A1a endpoints against a real Audiobookshelf server: PATCH /api/me/progress/{id} with the audio fields,
// POST /api/session/local, the HTTP Date header and reopening a closed session. Skipped unless ABP_LIVE_URL and
// ABP_LIVE_TOKEN_FILE are set (never in CI). It uses ONE item that has no progress row yet (the shortest such book, or
// ABP_LIVE_ITEM), and in cleanupTestCase removes everything it created: the progress row, the local session and the play
// sessions. It refuses to run on an item that already has progress. The token is never printed or written.
#include "abs_client.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSignalSpy>
#include <QtTest>

using namespace abp;

class TstAudioLive : public QObject {
    Q_OBJECT
    AbsClient *c = nullptr;
    QString item;
    double duration = 0;
    QStringList createdSessions;   // ids to delete again
    QString localId;
    QNetworkAccessManager nam;

    QByteArray call(const QByteArray &verb, const QString &path, int *status = nullptr, const QByteArray &body = {})
    {
        QNetworkRequest rq(QUrl(qEnvironmentVariable("ABP_LIVE_URL") + path));
        rq.setRawHeader("Authorization", "Bearer " + c->token().toUtf8());
        if (!body.isEmpty()) rq.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        QNetworkReply *r = nam.sendCustomRequest(rq, verb, body);
        QEventLoop loop;
        connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        if (status) *status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray b = r->readAll();
        r->deleteLater();
        return b;
    }
    BookProgress fetch(int *status)
    {
        QSignalSpy sp(c, &AbsClient::progressFetched);
        c->fetchProgressFor(item, 10000);
        if (!sp.wait(15000)) { *status = -1; return {}; }
        *status = sp.first().at(1).toInt();
        return sp.first().at(2).value<BookProgress>();
    }
private slots:
    void initTestCase()
    {
        const QString url = qEnvironmentVariable("ABP_LIVE_URL");
        const QString tf = qEnvironmentVariable("ABP_LIVE_TOKEN_FILE");
        if (url.isEmpty() || tf.isEmpty()) QSKIP("set ABP_LIVE_URL and ABP_LIVE_TOKEN_FILE to run");
        QFile f(tf);
        QVERIFY2(f.open(QIODevice::ReadOnly), "cannot read token file");
        c = new AbsClient(this);
        c->setServerUrl(QUrl(url));
        c->setToken(QString::fromUtf8(f.readAll()).trimmed());
        qRegisterMetaType<BookProgress>();
        // pick the item: shortest book without a progress row
        QSignalSpy me(c, &AbsClient::progressReady), libs(c, &AbsClient::librariesReady);
        c->fetchMe();
        QVERIFY(me.wait(15000));
        c->fetchLibraries();
        QVERIFY(libs.wait(15000));
        const auto li = libs.first().at(0).value<QVector<LibraryInfo>>();
        QVERIFY(!li.isEmpty());
        QSignalSpy items(c, &AbsClient::itemsReady);
        c->fetchItems(li.first().id);
        QVERIFY(items.wait(20000));
        const auto books = items.first().at(1).value<QVector<BookSummary>>();
        const QString want = qEnvironmentVariable("ABP_LIVE_ITEM");
        for (const BookSummary &b : books) {
            if (!b.hasAudio || b.durationSec < 600 || !c->progressFor(b.bookId).id.isEmpty()) continue;
            if (!want.isEmpty() ? b.bookId == want : (duration == 0 || b.durationSec < duration)) { item = b.bookId; duration = b.durationSec; }
        }
        if (item.isEmpty()) QSKIP("no book without a progress row to use as the throwaway item");
        int st = 0;
        fetch(&st);
        QCOMPARE(st, 404);   // really untouched
    }
    void cleanupTestCase()
    {
        if (!c || item.isEmpty()) return;
        int st = 0;
        // the progress row we created (progressId is the row id, not the item id)
        const QJsonObject row = QJsonDocument::fromJson(call("GET", "/api/me/progress/" + item, &st)).object();
        if (st == 200 && !row.value("id").toString().isEmpty())
            call("DELETE", "/api/me/progress/" + row.value("id").toString());
        if (!localId.isEmpty()) createdSessions << localId;
        for (const QString &s : createdSessions) call("DELETE", "/api/sessions/" + s);
        call("GET", "/api/me/progress/" + item, &st);
        QCOMPARE(st, 404);   // nothing of ours is left
    }

    void dateHeaderGivesAClockSkew()
    {
        QSignalSpy sp(c, &AbsClient::pingFinished);
        c->ping();
        QVERIFY(sp.wait(10000));
        QVERIFY2(qAbs(c->skewMs()) < 3600LL * 1000 * 24, "implausible skew");
        qInfo() << "skew ms (server minus device):" << c->skewMs();
    }
    void patchAudioFields()
    {
        AudioUpload u;
        u.bookId = item; u.positionSec = 123.5; u.durationSec = duration;
        QSignalSpy ok(c, &AbsClient::audioPositionUploaded);
        c->uploadAudioPosition(u);
        QVERIFY(ok.wait(15000));
        int st = 0;
        const BookProgress bp = fetch(&st);
        QCOMPARE(st, 200);
        QVERIFY(qAbs(bp.currentSec - 123.5) < 0.01);
        QVERIFY(qAbs(bp.progress - 123.5 / duration) < 1e-6);
    }
    void localSessionDeliversListeningTimeAndPosition()
    {
        localId = QStringLiteral("oriel-livetest-%1").arg(QDateTime::currentMSecsSinceEpoch());
        AudioUpload u;
        u.bookId = item; u.positionSec = 260; u.durationSec = duration; u.listenedSec = 3; u.sessionId = localId;
        u.startedAtMs = QDateTime::currentMSecsSinceEpoch() - 5000; u.startSec = 200; u.title = "Oriel live test";
        QSignalSpy ok(c, &AbsClient::audioPositionUploaded);
        c->uploadAudioPosition(u);
        QVERIFY(ok.wait(20000));
        int st = 0;
        const BookProgress bp = fetch(&st);
        QCOMPARE(st, 200);
        QVERIFY(qAbs(bp.currentSec - 260) < 0.01);
        // lastUpdate is the server's clock; after our PATCH it must be close to its own Date header
        QVERIFY2(qAbs(bp.lastUpdate - (QDateTime::currentMSecsSinceEpoch() + c->skewMs())) < 60000, "lastUpdate not near the server's now");
        const QJsonObject list = QJsonDocument::fromJson(call("GET", "/api/me/listening-sessions?itemsPerPage=20")).object();
        bool found = false;
        for (const auto &v : list.value("sessions").toArray())
            if (v.toObject().value("id").toString() == localId) { found = true; QCOMPARE(v.toObject().value("timeListening").toDouble(), 3.0); }
        QVERIFY2(found, "the local session was accepted but does not show up");
        // a repeat with the same id and total is idempotent
        c->uploadAudioPosition(u);
        QVERIFY(ok.wait(20000));
    }
    void closedSessionIsReopenedOnSync()
    {
        QSignalSpy started(c, &IPlaybackBackend::sessionStarted);
        c->startSession(item);
        QVERIFY(started.wait(20000));
        const QString id = started.first().at(0).value<PlaybackSession>().sessionId;
        createdSessions << id;
        // the server closes the session behind the client's back (what its inactivity timeout does): a sync is then a 404
        int st = 0;
        call("POST", "/api/session/" + id + "/close", &st, R"({"currentTime":261,"timeListened":0})");
        QCOMPARE(st, 200);
        QSignalSpy synced(c, &AbsClient::sessionSynced), reopened(c, &AbsClient::sessionReopened);
        c->syncSession(id, 262, 1);
        QVERIFY(synced.wait(20000));
        QCOMPARE(reopened.count(), 1);
        createdSessions << reopened.first().at(1).toString();
        QSignalSpy closed2(c, &AbsClient::sessionClosed);
        c->closeSession(id, 262, 0);
        QVERIFY(closed2.wait(15000));
    }
};

QTEST_MAIN(TstAudioLive)
#include "tst_audio_live.moc"
