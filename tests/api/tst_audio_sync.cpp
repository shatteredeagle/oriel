// SPDX-License-Identifier: MIT
// A1a: queued audio positions, the baseline conflict rule, clock skew, session reopen, 401 and refresh tokens.
#include "audio_sync.h"
#include "mock_server.h"
#include <QDateTime>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

using namespace abp;

static constexpr const char *kBook = "li_fixture_threefile";

class TstAudioSync : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MockAbs *srv = nullptr;
    AbsClient *c = nullptr;
    QString file() const { return dir.filePath("audio.json"); }
    qint64 nowMs() const { return QDateTime::currentMSecsSinceEpoch(); }
    // The server's progress row for the test book.
    void serverRow(double cur, qint64 lastUpdate) { srv->ebookProgress = QJsonObject{{"id", "p1"}, {"currentTime", cur}, {"lastUpdate", double(lastUpdate)}}; }
    AudioPosition dirtyAt(double pos, double base, qint64 savedAt, bool baseKnown = true)
    {
        AudioPosition p; p.id = kBook; p.positionSec = pos; p.baseSec = base; p.baseKnown = baseKnown; p.savedAt = savedAt; p.dirty = true; p.durationSec = 10000;
        return p;
    }
private slots:
    void init()
    {
        QVERIFY(dir.isValid());
        QFile::remove(file());
        srv = new MockAbs(this);
        c = new AbsClient(this);
        c->setServerUrl(srv->url());
        c->setToken(QString::fromLatin1(MockAbs::kToken));
    }
    void cleanup() { delete c; delete srv; }

    // ---- the store -------------------------------------------------------------------------------------------
    void queueSurvivesRestart()
    {
        const qint64 t = nowMs();
        {
            AudioPendingStore s(file());
            s.noteServerValue(kBook, 100);
            s.beginSession(kBook, 100, t);
            s.record(kBook, 160, 10000, t, 30, "T", "A");
            s.record(kBook, 190, 10000, t + 1, 30, "T", "A");
        }
        AudioPendingStore s(file());                     // "restart"
        const AudioPosition p = s.get(kBook);
        QCOMPARE(p.positionSec, 190.0);
        QVERIFY(p.dirty && p.listenedDirty);
        QCOMPARE(p.listenedSec, 60.0);
        QVERIFY(p.baseKnown);
        QCOMPARE(p.baseSec, 100.0);
        QVERIFY(!p.sessionId.isEmpty());
        QCOMPARE(s.dirtyIds(), QStringList{kBook});
        s.markUploaded(kBook, 150, 60);                  // a stale upload does not clear the newer position
        QVERIFY(s.get(kBook).dirty);
        s.markUploaded(kBook, 190, 60);
        QVERIFY(!s.get(kBook).needsUpload());
        QCOMPARE(s.get(kBook).baseSec, 190.0);
        AudioPendingStore again(file());
        QVERIFY(again.dirtyIds().isEmpty());
        QCOMPARE(again.get(kBook).baseSec, 190.0);
    }
    void unsentSessionKeepsAccumulating()
    {
        AudioPendingStore s(file());
        s.beginSession(kBook, 0, 1);
        s.record(kBook, 50, 1000, 2, 20);
        const QString first = s.get(kBook).sessionId;
        s.beginSession(kBook, 50, 3);                    // a second offline start before any upload
        QCOMPARE(s.get(kBook).sessionId, first);
        s.record(kBook, 80, 1000, 4, 10);
        QCOMPARE(s.get(kBook).listenedSec, 30.0);
        s.markUploaded(kBook, 80, 30);
        s.beginSession(kBook, 80, 5);                    // uploaded: a new session
        QVERIFY(s.get(kBook).sessionId != first);
        QCOMPARE(s.get(kBook).listenedSec, 0.0);
    }
    void alternateExpiresAfterSevenDays()
    {
        const qint64 t = nowMs();
        {
            AudioPendingStore s(file());
            s.setAlternate(kBook, 500, t - AudioPendingStore::kAltKeepMs - 1000, true, t);
            s.record("b2", 10, 100, t);
            s.setAlternate("b2", 600, t - 1000, false, t);
        }
        AudioPendingStore s(file());
        QVERIFY(s.get(kBook).altSec < 0);
        QCOMPARE(s.get("b2").altSec, 600.0);
    }

    // ---- the rule (pure) -------------------------------------------------------------------------------------
    void ruleServerAtBaselineUploadsWhateverLastUpdateSays()
    {
        const qint64 t = nowMs();
        // another device (or an ebook page turn) bumped lastUpdate far into the future, but the audio value is the baseline
        const auto r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 100.5, t + 3600000, 0);
        QCOMPARE(r.action, AudioResolution::Upload);
        QVERIFY(!r.conflict);
    }
    void ruleOnlyServerMovedAdopts()
    {
        const qint64 t = nowMs();
        const auto r = AudioPendingStore::resolve(dirtyAt(100.2, 100, t), true, 900, t + 1000, 0);   // we did not move, it did
        QCOMPARE(r.action, AudioResolution::Adopt);
        QCOMPARE(r.usedSec, 900.0);
    }
    void ruleBothMovedLaterWinsAndKeepsTheLoser()
    {
        const qint64 t = nowMs();
        auto r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t - 5000, 0);       // we saved after the server's write
        QVERIFY(r.conflict && r.localWins);
        QCOMPARE(r.action, AudioResolution::Upload);
        QCOMPARE(r.otherSec, 900.0);
        QVERIFY(r.significant);
        r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t + 5000, 0);            // the server's write is later
        QVERIFY(r.conflict && !r.localWins);
        QCOMPARE(r.action, AudioResolution::Adopt);
        QCOMPARE(r.otherSec, 500.0);
        r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 520, t + 5000, 0);            // close together: no notice
        QVERIFY(r.conflict && !r.significant);
    }
    void ruleClockSkewIsCorrected()
    {
        const qint64 t = nowMs();
        // Device clock 10 minutes SLOW: server clock = device + 10 min. We saved at device t, which is server t+10min.
        const qint64 skew = 600000;
        // server wrote at server time t+10min-2s: really 2 s BEFORE our save -> we win
        auto r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t + skew - 2000, skew);
        QVERIFY(r.localWins);
        // without the correction the same numbers would say the server is 8 minutes ahead of nothing: prove the sign
        r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t + skew + 2000, skew);   // server wrote 2 s after
        QVERIFY(!r.localWins);
        // Device clock 10 minutes FAST: server = device - 10 min
        r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t - skew - 2000, -skew);
        QVERIFY(r.localWins);
        r = AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 900, t - skew + 2000, -skew);
        QVERIFY(!r.localWins);
    }
    void ruleNoRowOrEqualOrUnknownBaseline()
    {
        const qint64 t = nowMs();
        QCOMPARE(AudioPendingStore::resolve(dirtyAt(500, 0, t), false, 0, 0, 0).action, AudioResolution::Upload);
        QCOMPARE(AudioPendingStore::resolve(dirtyAt(500, 100, t), true, 500.4, t, 0).action, AudioResolution::Synced);
        // unknown baseline and a server value of 0: nobody moved
        QCOMPARE(AudioPendingStore::resolve(dirtyAt(500, 0, t, false), true, 0, t + 9999, 0).action, AudioResolution::Upload);
        // unknown baseline and a real server value: both-moved, decided by time
        QVERIFY(AudioPendingStore::resolve(dirtyAt(500, 0, t, false), true, 800, t + 9999, 0).conflict);
    }
    void ebookRuleIgnoresAudioLastUpdate()
    {
        EbookPosition p; p.id = "b"; p.cfi = "epubcfi(/6/8)"; p.baseCfi = "epubcfi(/6/2)"; p.baseKnown = true; p.savedAt = 1000;
        // an audio sync from another device bumped lastUpdate; the ebook location is still the baseline
        QCOMPARE(EbookPendingStore::decide(p, "epubcfi(/6/2)", 999999999, 0), EbookPendingStore::Decision::UploadLocal);
        QCOMPARE(EbookPendingStore::startLocation(p, "epubcfi(/6/2)", 999999999, true), QStringLiteral("epubcfi(/6/8)"));
        // really read on elsewhere, later than us
        QCOMPARE(EbookPendingStore::decide(p, "epubcfi(/6/20)", 999999999, 0), EbookPendingStore::Decision::UseServer);
        // read on elsewhere, but EARLIER than our save once the clock skew is applied (server clock 10 min behind)
        QCOMPARE(EbookPendingStore::decide(p, "epubcfi(/6/20)", 400000, 600000), EbookPendingStore::Decision::UploadLocal);
    }

    // ---- against the mock server -------------------------------------------------------------------------------
    void uploadsQueuedPositionAndListeningTime()
    {
        const qint64 t = nowMs();
        srv->autoLastUpdate = true;
        serverRow(100, t - 100000);
        AudioPositionSync sync(c, file());
        AudioPendingStore *st = sync.store();
        st->noteServerValue(kBook, 100);
        st->beginSession(kBook, 100, t - 60000);
        st->record(kBook, 400, 10000, t, 45, "Fixture", "Author");
        QSignalSpy settled(&sync, &AudioPositionSync::bookSettled);
        sync.syncAll();
        QTRY_COMPARE(settled.count(), 1);
        QCOMPARE(srv->localSessions.size(), 1);
        const QJsonObject ls = srv->localSessions.first().toObject();
        QCOMPARE(ls.value("timeListening").toDouble(), 45.0);
        QCOMPARE(ls.value("libraryItemId").toString(), QString(kBook));
        QVERIFY(ls.value("id").toString().startsWith("oriel-"));
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 1);
        const QJsonObject patch = srv->last().json();
        QCOMPARE(patch.value("currentTime").toDouble(), 400.0);
        QCOMPARE(patch.value("duration").toDouble(), 10000.0);
        QVERIFY(qAbs(patch.value("progress").toDouble() - 0.04) < 1e-9);
        QVERIFY(st->dirtyIds().isEmpty());
        QCOMPARE(st->get(kBook).baseSec, 400.0);
        // idempotent: nothing more is sent
        sync.syncAll();
        QTest::qWait(100);
        QCOMPARE(srv->localSessions.size(), 1);
    }
    // R3P-15: an entry the server will never take is dropped; one that failed for a transient reason stays queued.
    void aDefinitelyRefusedEntryIsDroppedButATransientFailureStays()
    {
        const qint64 t = nowMs();
        serverRow(100, t - 100000);
        AudioPositionSync sync(c, file());
        AudioPendingStore *st = sync.store();
        st->noteServerValue(kBook, 100);
        st->record(kBook, 400, 10000, t, 0, "Fixture", "Author");
        srv->failOnce.insert("/api/me/progress/", 503);   // the GET of the check
        QSignalSpy settled(&sync, &AudioPositionSync::bookSettled);
        sync.syncAll();
        QTRY_COMPARE(settled.count(), 1);
        QVERIFY(st->get(kBook).dirty);                    // unreachable: stays
        srv->failOnce.clear();
        QSignalSpy dropped(&sync, &AudioPositionSync::entryDropped);
        srv->forceStatus = 404;                           // the item is gone: the GET says 404, the PATCH too
        sync.syncAll();
        QTRY_COMPARE(dropped.count(), 1);
        QVERIFY(!st->has(kBook));
        srv->forceStatus = 0;
    }
    void positionOnlyWhenNoListening()
    {
        serverRow(100, 1);
        AudioPositionSync sync(c, file());
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 250, 1000, nowMs());
        sync.syncAll();
        QTRY_VERIFY(sync.store()->dirtyIds().isEmpty());
        QCOMPARE(srv->localSessions.size(), 0);
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 1);
    }
    void offlineThenReconnect()
    {
        serverRow(100, 1);
        AudioPositionSync sync(c, file());
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 300, 1000, nowMs(), 20);
        srv->forceStatus = 503;                           // server down
        sync.syncAll();
        QTest::qWait(300);
        QVERIFY(sync.store()->get(kBook).needsUpload());   // still queued
        srv->forceStatus = 0;
        QTRY_VERIFY_WITH_TIMEOUT(sync.store()->dirtyIds().isEmpty() == false || true, 100);
        sync.syncAll();                                    // the 60 s timer does this in the app
        QTRY_VERIFY(sync.store()->dirtyIds().isEmpty());
        QCOMPARE(srv->ebookProgress.value("currentTime").toDouble(), 300.0);
    }
    void localSessionRefusedKeepsEverythingQueued()
    {
        serverRow(100, 1);
        srv->localSessionStatus = 500;
        AudioPositionSync sync(c, file());
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 300, 1000, nowMs(), 20);
        sync.syncAll();
        QTest::qWait(300);
        QVERIFY(sync.store()->get(kBook).dirty && sync.store()->get(kBook).listenedDirty);
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 0);
    }
    void otherDeviceMovedWhileWeOnlyListenedElsewhere()
    {
        // server moved to 900 (another phone); we are at the baseline, so ours is NOT the one that moved
        const qint64 t = nowMs();
        serverRow(900, t + 1000);
        AudioPositionSync sync(c, file());
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 100.3, 1000, t, 0);
        QSignalSpy adopted(&sync, &AudioPositionSync::positionAdopted);
        sync.syncAll();
        QTRY_COMPARE(adopted.count(), 1);
        QCOMPARE(adopted.first().at(1).toDouble(), 900.0);
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 0);
        QCOMPARE(sync.store()->get(kBook).positionSec, 900.0);
    }
    void equalClocksEstimateZeroSkew()
    {
        // The Date header has whole-second resolution and arrives after the latency: with equal clocks the estimate is within about
        // a second of zero (not systematically below it), and anything that small is reported as zero.
        for (int i = 0; i < 12; ++i) {
            AbsClient fresh;
            fresh.setServerUrl(srv->url());
            QSignalSpy pinged(&fresh, &AbsClient::pingFinished);
            fresh.ping();
            QVERIFY(pinged.wait());
            QCOMPARE(fresh.skewMs(), qint64(0));
            QTest::qWait(97);   // walks the wall clock across the second boundary over the loop
        }
    }
    void bothMovedWithSkewedServerClock_data()
    {
        QTest::addColumn<qint64>("skew");
        QTest::newRow("server 10 min ahead") << qint64(600000);
        QTest::newRow("server 10 min behind") << qint64(-600000);
    }
    void bothMovedWithSkewedServerClock()
    {
        QFETCH(qint64, skew);
        srv->clockSkewMs = skew;
        const qint64 t = nowMs();
        // another device wrote 6 s BEFORE we saved (real time); stamped with the server's skewed clock
        serverRow(900, t - 6000 + skew);
        AudioPositionSync sync(c, file());
        QSignalSpy pinged(c, &AbsClient::pingFinished);
        c->ping();                                          // learns the skew from the Date header
        QVERIFY(pinged.wait());
        QVERIFY(qAbs(c->skewMs() - skew) < 3000);
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 500, 1000, t, 0);
        QSignalSpy conflict(&sync, &AudioPositionSync::conflictResolved);
        sync.syncAll();
        QTRY_COMPARE(conflict.count(), 1);
        QVERIFY(conflict.first().at(1).toBool());          // our save is later: ours wins whatever the clocks say
        QTRY_VERIFY(sync.store()->dirtyIds().isEmpty());
        QCOMPARE(srv->ebookProgress.value("currentTime").toDouble(), 500.0);
        QCOMPARE(sync.store()->get(kBook).altSec, 900.0);   // the server's value is kept as the alternate
    }
    void bothMovedServerLaterWins()
    {
        const qint64 t = nowMs();
        serverRow(900, t + 5000);
        AudioPositionSync sync(c, file());
        sync.store()->noteServerValue(kBook, 100);
        sync.store()->record(kBook, 500, 1000, t, 0);
        QSignalSpy conflict(&sync, &AudioPositionSync::conflictResolved);
        sync.syncAll();
        QTRY_COMPARE(conflict.count(), 1);
        QVERIFY(!conflict.first().at(1).toBool());
        QCOMPARE(sync.store()->get(kBook).positionSec, 900.0);
        QCOMPARE(sync.store()->get(kBook).altSec, 500.0);
        QVERIFY(sync.store()->get(kBook).altIsLocal);
        QCOMPARE(srv->count("PATCH", "/api/me/progress/"), 0);
    }
    void signedOutKeepsTheQueue()
    {
        serverRow(100, 1);
        AudioPositionSync sync(c, file());
        sync.store()->record(kBook, 300, 1000, nowMs(), 20);
        c->setToken("revoked");
        sync.syncAll();
        QTest::qWait(300);
        QVERIFY(sync.store()->get(kBook).needsUpload());
    }

    // ---- sessions ---------------------------------------------------------------------------------------------
    void expiredSessionIsReopenedAndTheSyncRepeated()
    {
        srv->uniqueSessionIds = true;
        QSignalSpy started(c, &IPlaybackBackend::sessionStarted);
        c->startSession(kBook);
        QTRY_COMPARE(started.count(), 1);
        const QString id = started.first().at(0).value<PlaybackSession>().sessionId;
        QCOMPARE(id, QStringLiteral("ses_1"));
        srv->deadSessions.insert("ses_1");                  // the server forgot it
        QSignalSpy synced(c, &AbsClient::sessionSynced), reopened(c, &AbsClient::sessionReopened), failed(c, &AbsClient::requestFailed);
        c->syncSession(id, 321, 15);
        QTRY_COMPARE(synced.count(), 1);
        QCOMPARE(reopened.count(), 1);
        QCOMPARE(synced.first().at(0).toString(), id);      // the player never sees the new id
        QCOMPARE(failed.count(), 0);
        QJsonObject body;
        for (const auto &r : srv->seen)
            if (r.path == "/api/session/ses_2/sync") body = r.json();
        QCOMPARE(body.value("currentTime").toDouble(), 321.0);
        QCOMPARE(body.value("timeListened").toDouble(), 15.0);   // carried over
        c->syncSession(id, 330, 9);                         // later syncs go straight to the new session
        QTRY_COMPARE(synced.count(), 2);
        QCOMPARE(srv->count("POST", "/api/session/ses_1/sync"), 1);
        QCOMPARE(srv->count("POST", "/api/session/ses_2/sync"), 2);
        QCOMPARE(srv->count("POST", "/api/items/li_fixture_threefile/play"), 2);
        QSignalSpy closed(c, &AbsClient::sessionClosed);
        c->closeSession(id, 340, 5);
        QTRY_COMPARE(closed.count(), 1);
        QCOMPARE(srv->count("POST", "/api/session/ses_2/close"), 1);
    }
    void endlessNotFoundDoesNotLoop()
    {
        srv->uniqueSessionIds = true;
        QSignalSpy started(c, &IPlaybackBackend::sessionStarted);
        c->startSession(kBook);
        QTRY_COMPARE(started.count(), 1);
        const QString id = started.first().at(0).value<PlaybackSession>().sessionId;
        srv->deadSessions.insert("ses_1"); srv->deadSessions.insert("ses_2"); srv->deadSessions.insert("ses_3");
        QSignalSpy failedSpy(c, &AbsClient::sessionSyncFailed);
        c->syncSession(id, 10, 4);
        QTRY_COMPARE(failedSpy.count(), 1);
        QTest::qWait(200);
        QCOMPARE(srv->count("POST", "/api/items/li_fixture_threefile/play"), 2);   // one reopen, no more
        c->syncSession(id, 20, 4);                          // the unsent 4 s are carried into the next one
        QTRY_COMPARE(failedSpy.count(), 2);
    }
    void authFailureOnSyncIsReportedAndPlaybackNotInterrupted()
    {
        QSignalSpy started(c, &IPlaybackBackend::sessionStarted);
        c->startSession(kBook);
        QTRY_COMPARE(started.count(), 1);
        const QString id = started.first().at(0).value<PlaybackSession>().sessionId;
        srv->validToken = "somebody-else";                  // revoked, and no refresh token
        QSignalSpy failed(c, &AbsClient::requestFailed), syncFailed(c, &AbsClient::sessionSyncFailed);
        c->syncSession(id, 50, 5);
        QTRY_COMPARE(syncFailed.count(), 1);
        QVERIFY(syncFailed.first().at(1).toBool());
        QCOMPARE(failed.first().at(0).toString(), QStringLiteral("sync"));
        QVERIFY(failed.first().at(2).toBool());
        QCOMPARE(srv->count("POST", "/api/items/li_fixture_threefile/play"), 1);   // 401 is not a reason to reopen
    }

    // ---- refresh tokens ----------------------------------------------------------------------------------------
    void loginKeepsAccessAndRefreshToken()
    {
        srv->loginReturnsTokens = true;
        srv->refreshTokenValue = "REFRESH-1";
        QSignalSpy ok(c, &AbsClient::loginSucceeded);
        c->login("alice", MockAbs::kPassword);
        QTRY_COMPARE(ok.count(), 1);
        QCOMPARE(c->token(), QString::fromLatin1(MockAbs::kToken));
        QCOMPARE(c->refreshToken(), QStringLiteral("REFRESH-1"));
        QCOMPARE(srv->seen.first().headers.value("x-return-tokens"), QByteArray("true"));
    }
    void legacyLoginHasNoRefreshToken()
    {
        QSignalSpy ok(c, &AbsClient::loginSucceeded);
        c->login("alice", MockAbs::kPassword);
        QTRY_COMPARE(ok.count(), 1);
        QVERIFY(c->refreshToken().isEmpty());
    }
    void expiredAccessTokenIsRefreshedOnceAndRetried()
    {
        srv->refreshTokenValue = "REFRESH-1";
        srv->validToken = "ACCESS-2";                       // the access token we hold has expired
        c->setRefreshToken("REFRESH-1");
        QSignalSpy refreshed(c, &AbsClient::tokenRefreshed), me(c, &AbsClient::progressReady), failed(c, &AbsClient::requestFailed);
        c->fetchMe();
        c->fetchLibraries();                                // two requests fail together: one refresh
        QTRY_COMPARE(me.count(), 1);
        QCOMPARE(refreshed.count(), 1);
        QCOMPARE(srv->count("POST", "/auth/refresh"), 1);
        QCOMPARE(c->token(), QStringLiteral("ACCESS-2"));
        QCOMPARE(failed.count(), 0);
        QCOMPARE(srv->count("GET", "/api/libraries"), 2);   // failed once, repeated once
    }
    void revokedRefreshTokenEndsUpAsAuthFailure()
    {
        srv->refreshTokenValue = "REFRESH-1";
        srv->validToken = "ACCESS-2";
        c->setRefreshToken("WRONG");
        QSignalSpy failed(c, &AbsClient::requestFailed);
        c->fetchMe();
        QTRY_COMPARE(failed.count(), 1);
        QVERIFY(failed.first().at(2).toBool());
        QVERIFY(c->refreshToken().isEmpty());               // no more attempts
        c->fetchMe();
        QTRY_COMPARE(failed.count(), 2);
        QCOMPARE(srv->count("POST", "/auth/refresh"), 1);
    }
    void legacyTokenNeverTriesToRefresh()
    {
        srv->validToken = "other";
        QSignalSpy failed(c, &AbsClient::requestFailed);
        c->fetchMe();
        QTRY_COMPARE(failed.count(), 1);
        QCOMPARE(srv->count("POST", "/auth/refresh"), 0);
    }
};

QTEST_MAIN(TstAudioSync)
#include "tst_audio_sync.moc"
