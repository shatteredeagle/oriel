// SPDX-License-Identifier: MIT
// Cross-device position sync in OrielCore: a server position that arrives by push (socket) or pull (GET /api/me) goes through
// the baseline rule: adopted when this device has no unsynced move, a conflict when it has, a move of the parked book when it
// is loaded and paused, only an alternate while it plays. Plus the catch-up triggers and the extra-header plumbing.
#include "fake_socketio.h"
#include "fakes.h"
#include "mock_server.h"
#include "audio_sync.h"
#include "finished_marks.h"
#include "oriel_core.h"
#include "sync_now.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonObject>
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
constexpr const char *kLibBook = "dc203264-9cec-5164-95fb-ee1df9462ecd";   // in fixtures/library-items.json and me.json (25 %)
constexpr const char *kPlayBook = "li_fixture_threefile";                   // what the mock's /play answers with
}

class TstCoreSync : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MemoryStore store;
    MockAbs *mock = nullptr;
    abptest::FakeOutput *out = nullptr;
    OrielCore *core = nullptr;

    static BookProgress prog(double sec, qint64 lastUpdate, double of = 10000)
    {
        BookProgress p;
        p.currentSec = sec; p.progress = sec / of; p.lastUpdate = lastUpdate; p.id = "mp";
        return p;
    }
    qint64 serverNow() const { return QDateTime::currentMSecsSinceEpoch() + core->client()->skewMs(); }
    AudioPendingStore *st() const { return core->audioSync()->store(); }

private slots:
    void init()
    {
        QVERIFY(dir.isValid());
        mock = new MockAbs(this);
        out = new abptest::FakeOutput(this);
        auto *s = new QSettings(dir.filePath("app.ini"), QSettings::IniFormat, this);
        auto *ss = new QSettings(dir.filePath("session.ini"), QSettings::IniFormat, this);
        CoreOptions o;
        o.output = out;
        o.tokenStore = &store;
        o.settings = s;
        o.sessionSettings = ss;
        o.downloadsDir = dir.filePath("data");
        o.coversDir = dir.filePath("covers");
        o.mediaSession = false;
        o.player.tickIntervalMs = 0;
        o.player.autoPlayOnLoad = false;
        o.watchNetwork = false;   // the tests call noteNetworkRegained() themselves
        core = new OrielCore(o, this);
        core->session()->login(mock->url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core->session()->loggedIn(), qPrintable(core->session()->error()));
        QTRY_VERIFY(core->library()->totalCount() > 0);
    }
    void cleanup()
    {
        delete core;
        delete out;
        delete mock;
        core = nullptr;
        QDir(dir.path()).removeRecursively();
        QDir().mkpath(dir.path());
        store.tokens.clear();
    }

    void adoptsTheServerPositionWhenThisDeviceHasNoUnsyncedMove()
    {
        st()->noteServerValue(kLibBook, 100);
        core->applyRemoteProgress(kLibBook, prog(5000, serverNow()), "socket", "Chrome");
        const AudioPosition p = st()->get(kLibBook);
        QCOMPARE(p.positionSec, 5000.0);
        QCOMPARE(p.baseSec, 5000.0);
        QVERIFY(!p.dirty);
        QVERIFY(p.baseKnown);
        // Home / Resume read the library model
        bool found = false;
        for (const BookSummary &b : core->library()->allBooks())
            if (b.bookId == kLibBook) { found = true; QCOMPARE(b.progress, 0.5); }
        QVERIFY(found);
        QCOMPARE(core->client()->progressFor(kLibBook).currentSec, 5000.0);   // the client's cache follows too
    }

    void ourOwnEchoChangesNothing()
    {
        st()->adopt(kLibBook, 700, 1);
        QSignalSpy adopted(core->audioSync(), &AudioPositionSync::positionAdopted);
        core->applyRemoteProgress(kLibBook, prog(700.4, serverNow()), "socket");
        QCOMPARE(adopted.count(), 0);
        QCOMPARE(st()->get(kLibBook).positionSec, 700.0);
    }

    void conflictServerLaterWinsAndTellsTheUser()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 300, 10000, QDateTime::currentMSecsSinceEpoch() - 60000);   // we moved offline a minute ago
        QSignalSpy conflict(core->audioSync(), &AudioPositionSync::conflictResolved);
        core->applyRemoteProgress(kLibBook, prog(900, serverNow()), "socket");   // the other device moved later
        QCOMPARE(conflict.count(), 1);
        QCOMPARE(conflict.at(0).at(1).toBool(), false);   // local did not win
        QCOMPARE(conflict.at(0).at(5).toBool(), true);    // 600 s apart: significant
        const AudioPosition p = st()->get(kLibBook);
        QCOMPARE(p.positionSec, 900.0);
        QVERIFY(!p.dirty);
        QCOMPARE(p.altSec, 300.0);                         // our move is kept for 7 days
        QVERIFY(p.altIsLocal);
        QVERIFY(core->player()->notice().contains("another device"));
    }

    void conflictLocalLaterKeepsOursAndUploads()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 300, 10000, QDateTime::currentMSecsSinceEpoch());
        QSignalSpy conflict(core->audioSync(), &AudioPositionSync::conflictResolved);
        core->applyRemoteProgress(kLibBook, prog(900, serverNow() - 3600 * 1000), "socket");
        QCOMPARE(conflict.count(), 1);
        QCOMPARE(conflict.at(0).at(1).toBool(), true);
        const AudioPosition p = st()->get(kLibBook);
        QCOMPARE(p.positionSec, 300.0);
        QCOMPARE(p.altSec, 900.0);
        QVERIFY(!p.altIsLocal);
        QTRY_VERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);   // and the queue uploads it
    }

    void onlyTheServerMovedAdoptsWithoutANotice()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 100, 10000, 1);   // dirty but still at the baseline
        QSignalSpy conflict(core->audioSync(), &AudioPositionSync::conflictResolved);
        core->applyRemoteProgress(kLibBook, prog(4000, serverNow()), "pull");
        QCOMPARE(conflict.count(), 0);
        QCOMPARE(st()->get(kLibBook).positionSec, 4000.0);
        QVERIFY(core->player()->notice().isEmpty());
    }

    void aParkedBookFollowsTheOtherDevice()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        QVERIFY(!core->player()->playing());
        const double before = core->player()->positionSec();
        core->applyRemoteProgress(kPlayBook, prog(3100, serverNow() + 5000), "socket", "Orion (Firefox)");
        QCOMPARE(core->player()->positionSec(), 3100.0);
        QVERIFY(before != 3100.0);
        QCOMPARE(core->player()->notice(), QStringLiteral("Position updated from Orion (Firefox)"));
        QCOMPARE(st()->get(kPlayBook).positionSec, 3100.0);
        // no upload was triggered by the move: the server already holds it
        QCOMPARE(mock->count("PATCH", "/api/me/progress/"), 0);
    }

    void aPlayingBookIsNeverSeekedOnlyRecorded()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->player()->seek(500);
        core->player()->play();
        QVERIFY(core->player()->playing());
        st()->noteServerValue(kPlayBook, 500);
        QSignalSpy conflict(core->audioSync(), &AudioPositionSync::conflictResolved);
        core->applyRemoteProgress(kPlayBook, prog(2000, serverNow() + 1000), "socket", "Pixel");
        QCOMPARE(core->player()->positionSec(), 500.0);   // not moved under the listener
        QVERIFY(core->player()->notice().contains("Kept this device's position"));   // the existing conflict notice, not "Position updated"
        QCOMPARE(st()->get(kPlayBook).altSec, 2000.0);
        QCOMPARE(conflict.count(), 1);                    // 1500 s apart: the existing notice rule
        QCOMPARE(conflict.at(0).at(1).toBool(), true);
        // an echo of our own last sync is ignored
        core->applyRemoteProgress(kPlayBook, prog(500.3, serverNow()), "socket");
        QCOMPARE(conflict.count(), 1);
    }

    // ---- the server marker: where the server holds the loaded book when it is not where this device is ----
    void theMarkerShowsWhereTheServerIsWhileTheBookPlaysHere()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->player()->seek(500);
        core->player()->play();
        QVERIFY(core->player()->playing());
        st()->noteServerValue(kPlayBook, 500);
        QSignalSpy spy(core->player(), &PlayerController::serverPositionChanged);
        QCOMPARE(core->player()->serverPositionSec(), -1.0);
        core->applyRemoteProgress(kPlayBook, prog(2000, serverNow() + 1000), "socket", "Pixel");
        QCOMPARE(core->player()->positionSec(), 500.0);                 // the listener is not moved
        QCOMPARE(core->player()->serverPositionSec(), 2000.0);
        QCOMPARE(core->player()->serverDevice(), QStringLiteral("Pixel"));
        QVERIFY(spy.count() >= 1);
        // our own sync reaching the server: it holds our position again, the marker goes
        emit core->audioSync()->positionUploaded(kPlayBook, 520);
        QCOMPARE(core->player()->serverPositionSec(), -1.0);
        // an echo of our own last sync changes nothing either
        core->applyRemoteProgress(kPlayBook, prog(2000, serverNow() + 2000), "socket", "Pixel");
        QCOMPARE(core->player()->serverPositionSec(), 2000.0);
        core->applyRemoteProgress(kPlayBook, prog(500.3, serverNow()), "socket");     // equal to what we last sent (500): the echo
        QCOMPARE(core->player()->serverPositionSec(), -1.0);
    }

    void noMarkerWhenTheParkedBookJustFollowedTheServer()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->applyRemoteProgress(kPlayBook, prog(3100, serverNow() + 5000), "socket", "Orion");
        QCOMPARE(core->player()->positionSec(), 3100.0);                // paused: adopted and followed
        QCOMPARE(core->player()->serverPositionSec(), -1.0);
    }

    void noMarkerWhenTheServerIsWithinFifteenSecondsOfThisDevice()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->player()->seek(500);
        core->player()->play();
        st()->noteServerValue(kPlayBook, 500);
        core->applyRemoteProgress(kPlayBook, prog(510, serverNow() + 1000), "socket", "Pixel");
        QCOMPARE(core->player()->serverPositionSec(), -1.0);
    }

    void noMarkerWhenThisDevicesUnsyncedPositionIsTheNewerOne()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        st()->noteServerValue(kPlayBook, 100);
        st()->record(kPlayBook, 800, 10000, QDateTime::currentMSecsSinceEpoch());      // moved offline just now
        core->applyRemoteProgress(kPlayBook, prog(4000, serverNow() - 3600 * 1000), "socket", "Pixel");   // the server's is older
        QCOMPARE(core->player()->serverPositionSec(), -1.0);                            // ours goes up; nothing to jump to
    }

    void readingPositionIsAdoptedAndTheReaderIsTold()
    {
        QSignalSpy followed(core, &OrielCore::ebookFollowed);
        BookProgress bp = prog(22326.175, serverNow());   // the row's audio position is what me.json said: only the reading moved
        bp.ebookLocation = "epubcfi(/6/10!/4/2:5)";
        bp.ebookProgress = 0.4;
        core->applyRemoteProgress(kLibBook, bp, "socket");
        QCOMPARE(followed.count(), 1);
        QCOMPARE(followed.at(0).at(1).toString(), QStringLiteral("epubcfi(/6/10!/4/2:5)"));
        const EbookPosition p = core->ebookPositions()->get(kLibBook);
        QCOMPARE(p.cfi, QStringLiteral("epubcfi(/6/10!/4/2:5)"));
        QVERIFY(!p.dirty);
        // the same event again (our own echo, or a replay) is silent
        core->applyRemoteProgress(kLibBook, bp, "socket");
        QCOMPARE(followed.count(), 1);
    }

    void readingConflictLaterWins()
    {
        EbookPosition mine;
        mine.id = kLibBook; mine.cfi = "epubcfi(/6/2)"; mine.fraction = 0.1; mine.savedAt = QDateTime::currentMSecsSinceEpoch() - 120000;
        core->ebookPositions()->put(mine);
        core->ebookPositions()->setBaseline(kLibBook, "epubcfi(/6/1)");
        BookProgress bp = prog(22326.175, serverNow());
        bp.ebookLocation = "epubcfi(/6/20)";
        bp.ebookProgress = 0.7;
        core->applyRemoteProgress(kLibBook, bp, "pull");
        QCOMPARE(core->ebookPositions()->get(kLibBook).cfi, QStringLiteral("epubcfi(/6/20)"));
        QVERIFY(!core->ebookPositions()->get(kLibBook).dirty);
    }

    void socketEventEndToEnd()
    {
        FakeSocketIo fake;
        core->client()->setServerUrl(fake.httpUrl());   // from here on the "server" is the fake socket endpoint
        core->client()->setToken(QStringLiteral("GOOD"));
        core->realtime()->reconnectNow();
        QTRY_VERIFY(core->realtime()->isOnline());
        st()->noteServerValue(kLibBook, 10);
        fake.progressEvent(kLibBook, 6000, serverNow(), "Orion (Firefox)");
        QTRY_COMPARE(st()->get(kLibBook).positionSec, 6000.0);
    }

    void userUpdatedFromAPatchIsAppliedLikeAPull()
    {
        FakeSocketIo fake;
        core->client()->setServerUrl(fake.httpUrl());
        core->client()->setToken(QStringLiteral("GOOD"));
        core->realtime()->reconnectNow();
        QTRY_VERIFY(core->realtime()->isOnline());
        st()->noteServerValue(kLibBook, 10);
        fake.userUpdatedEvent(QJsonArray{QJsonObject{{"id", "mp1"}, {"libraryItemId", kLibBook}, {"episodeId", QJsonValue::Null}, {"currentTime", 7000.0},
                                                      {"progress", 0.7}, {"lastUpdate", double(serverNow())}}});
        QTRY_COMPARE(st()->get(kLibBook).positionSec, 7000.0);
        QCOMPARE(core->client()->progressFor(kLibBook).currentSec, 7000.0);
    }

    void catchUpIsOneBatchedGetOfApiMe()
    {
        const int before = mock->count("GET", "/api/me");
        QSignalSpy pulled(core->client(), &AbsClient::progressPulled);
        core->catchUp("test");
        core->catchUp("test");   // coalesced: one in flight, one more after it
        QTRY_VERIFY(pulled.count() >= 1);
        QTRY_COMPARE(mock->count("GET", "/api/me") - before, 2);
        // me.json says 25 % for kLibBook: adopted into the store without anybody opening the book
        QCOMPARE(st()->get(kLibBook).positionSec, 22326.175);
    }

    void networkRegainedUploadsTheQueueAtOnce()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 4321, 89304.7, QDateTime::currentMSecsSinceEpoch());
        QVERIFY(st()->get(kLibBook).dirty);
        const int gets = mock->count("GET", "/api/me");
        core->noteNetworkRegained();
        QTRY_VERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);
        QVERIFY(mock->count("GET", "/api/me") > gets);   // and the catch-up pull
        QTRY_VERIFY(!st()->get(kLibBook).dirty);
    }

    // ---- "Mark as finished / not finished" (docs/sync.md): the user's choice wins over older server state
    const BookSummary *entry(const char *id) const
    {
        for (const BookSummary &b : core->library()->allBooks()) if (b.bookId == id) return &b;
        return nullptr;
    }
    QJsonObject lastProgressPatch() const
    {
        for (int i = mock->seen.size() - 1; i >= 0; --i)
            if (mock->seen.at(i).method == "PATCH" && mock->seen.at(i).path.startsWith("/api/me/progress/")) return mock->seen.at(i).json();
        return {};
    }

    void markFinishedChangesTheLibraryAtOnceAndPatchesTheServer()
    {
        QVERIFY(!entry(kLibBook)->isFinished);
        core->library()->markFinished(kLibBook, true);
        QVERIFY(entry(kLibBook)->isFinished);                  // optimistic: no round trip yet
        QCOMPARE(entry(kLibBook)->progress, 1.0);
        QTRY_VERIFY(mock->count("PATCH", QByteArray("/api/me/progress/") + kLibBook) >= 1);
        const QJsonObject b = lastProgressPatch();
        QCOMPARE(b.value("isFinished").toBool(), true);
        QCOMPARE(b.value("progress").toDouble(), 1.0);
        QCOMPARE(b.value("currentTime").toDouble(), 89304.7);
        QTRY_VERIFY(core->finishedMarks()->dirtyIds().isEmpty());   // accepted: nothing left to send
    }

    void notFinishedKeepsThePositionAndTheUndoRestoresIt()
    {
        core->library()->markFinished(kLibBook, true);
        QTRY_VERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        core->library()->markFinished(kLibBook, false);         // the Undo
        QVERIFY(!entry(kLibBook)->isFinished);
        QCOMPARE(entry(kLibBook)->progress, 0.25);              // back where it was before the mark
        QTRY_VERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        const QJsonObject b = lastProgressPatch();
        QCOMPARE(b.value("isFinished").toBool(), false);
        QCOMPARE(b.value("currentTime").toDouble(), 22326.175);   // the position was kept, not reset
    }

    void notFinishedOnABookThatEndedStartsOver()
    {
        // Dracula is finished on the server (progress 1): "not finished" with the position at the very end restarts it
        const char *dracula = "20ac5f47-67cf-57ce-b1b2-7ddeacc8f85a";
        QVERIFY(entry(dracula)->isFinished);
        core->library()->markFinished(dracula, false);
        QVERIFY(!entry(dracula)->isFinished);
        QCOMPARE(entry(dracula)->progress, 0.0);
        QTRY_VERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        QCOMPARE(lastProgressPatch().value("currentTime").toDouble(), 0.0);
        QCOMPARE(lastProgressPatch().value("isFinished").toBool(), false);
    }

    void aMarkMadeOfflineIsQueuedAndSentWhenTheNetworkReturns()
    {
        mock->forceStatus = 503;                                 // the server is unreachable
        mock->replyDelayMs = 200;                                // the failure is still on its way when the network "returns"
        core->library()->markFinished(kLibBook, true);
        QTRY_VERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);   // tried (the request is in flight, the 503 not read yet)
        QCOMPARE(core->finishedMarks()->dirtyIds(), QStringList{QString::fromLatin1(kLibBook)});
        QVERIFY(entry(kLibBook)->isFinished);                    // the tile still shows it
        // it is on disk: a new store on the same file still owes it
        FinishedMarks again(QDir(dir.filePath("data")).filePath("finished-marks.json"));
        QCOMPARE(again.dirtyIds(), QStringList{QString::fromLatin1(kLibBook)});
        mock->forceStatus = 0;
        mock->replyDelayMs = 0;
        mock->seen.clear();
        core->noteNetworkRegained();   // arrives while the first PATCH is unanswered: must not be lost (it used to wait for the 60 s timer)
        QTRY_VERIFY_WITH_TIMEOUT(core->finishedMarks()->dirtyIds().isEmpty(), 10000);
        QCOMPARE(lastProgressPatch().value("isFinished").toBool(), true);
    }

    void aServerEchoCannotFlipTheMarkBack()
    {
        mock->forceStatus = 503;
        core->library()->markFinished(kLibBook, true);
        QTRY_VERIFY(!core->finishedMarks()->dirtyIds().isEmpty());
        // the socket (or a pull) still carries the older row: 25 %, not finished
        core->applyRemoteProgress(kLibBook, prog(22326.175, serverNow() + 60000, 89304.7), "socket", "Other");
        QVERIFY(entry(kLibBook)->isFinished);
        QCOMPARE(entry(kLibBook)->progress, 1.0);
        mock->forceStatus = 0;
        core->noteNetworkRegained();
        QTRY_VERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        // accepted a moment ago: a late echo of the old row is still ignored
        core->applyRemoteProgress(kLibBook, prog(22326.175, serverNow(), 89304.7), "socket");
        QVERIFY(entry(kLibBook)->isFinished);
    }

    void aLibraryRefreshDoesNotUndoAQueuedMark()
    {
        mock->forceStatus = 503;
        core->library()->markFinished(kLibBook, true);
        QVERIFY(!core->finishedMarks()->dirtyIds().isEmpty());
        QVector<BookSummary> fresh = core->library()->allBooks();   // what a refresh brings: the server's older state
        for (BookSummary &b : fresh) if (b.bookId == kLibBook) { b.isFinished = false; b.progress = 0.25; }
        core->library()->setBooks(fresh);
        QVERIFY(entry(kLibBook)->isFinished);
    }

    // docs/review P1: a pull used to scan the whole book list once per progress row. A few thousand books must cost about the
    // same per row as a few hundred: 4x the books may take well under the 16x a quadratic pull would need.
    void aPullDoesNotScaleQuadraticallyWithTheLibrary()
    {
        auto timedPull = [&](int n) {
            QVector<BookSummary> books;
            QHash<QString, BookProgress> rows;
            for (int i = 0; i < n; ++i) {
                BookSummary b;
                b.bookId = QStringLiteral("perf-%1").arg(i);
                b.title = QStringLiteral("Book %1").arg(i);
                b.hasAudio = true;
                b.durationSec = 3600;
                books.push_back(b);
                BookProgress p;
                p.currentSec = 100 + i % 1000; p.progress = p.currentSec / 3600; p.lastUpdate = serverNow(); p.id = "mp";
                rows.insert(b.bookId, p);
            }
            core->library()->setBooks(books);
            QElapsedTimer t;
            t.start();
            emit core->client()->progressReady(rows);
            const qint64 ms = t.elapsed();
            // behaviour is unchanged: the last book was updated through the index
            const BookSummary *last = core->library()->findBook(QStringLiteral("perf-%1").arg(n - 1));
            if (!last || last->progress <= 0) return qint64(-1);
            return ms;
        };
        const qint64 first = timedPull(1500);
        QVERIFY(first >= 0);
        const qint64 small = std::max<qint64>(first, 20);   // floor: a few ms of noise must not decide the ratio
        const qint64 big = timedPull(6000);
        QVERIFY(big >= 0);
        qInfo("pull: 1500 books %lld ms, 6000 books %lld ms", small, big);
        QVERIFY2(big < small * 10, qPrintable(QStringLiteral("small %1 ms, big %2 ms").arg(small).arg(big)));
        QVERIFY2(big < 30000, "an absolute ceiling for a slow runner");
    }

    void theQueueOfPositionsDoesNotPutTheOldPositionBack()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 300, 89304.7, QDateTime::currentMSecsSinceEpoch());   // an offline position the server has not got
        QVERIFY(st()->get(kLibBook).dirty);
        core->library()->markFinished(kLibBook, true);
        QVERIFY(!st()->get(kLibBook).dirty);                     // it must not be uploaded over the mark
        QCOMPARE(st()->get(kLibBook).positionSec, 89304.7);
    }

    void foregroundAndCarCatchUp()
    {
        int n = mock->count("GET", "/api/me");
        core->noteForeground(true);
        QTRY_VERIFY(mock->count("GET", "/api/me") > n);
        n = mock->count("GET", "/api/me");
        core->noteCarConnected();
        QTRY_VERIFY(mock->count("GET", "/api/me") > n);
    }

    // ---- Sync now (docs/sync.md): library re-fetch + progress pull + queue push, with a state for the UI
    void syncNowRefreshesLibraryPullsProgressAndPushesTheQueue()
    {
        st()->noteServerValue(kLibBook, 100);
        st()->record(kLibBook, 4321, 89304.7, QDateTime::currentMSecsSinceEpoch());
        QVERIFY(st()->get(kLibBook).dirty);
        const int libs = mock->count("GET", "/api/libraries");
        const int me = mock->count("GET", "/api/me");
        const int items = mock->count("GET", "/api/libraries/");
        SyncNow *sn = core->syncNow();
        QCOMPARE(sn->state(), QStringLiteral("idle"));
        QCOMPARE(sn->lastSyncedMs(), qint64(0));
        QSignalSpy changed(sn, &SyncNow::changed);
        sn->syncNow();
        QCOMPARE(sn->state(), QStringLiteral("syncing"));
        QVERIFY(sn->busy());
        sn->syncNow();   // ignored while a pass runs
        QTRY_COMPARE_WITH_TIMEOUT(sn->state(), QStringLiteral("synced"), 10000);
        QVERIFY(sn->lastSyncedMs() > 0);
        QVERIFY(sn->error().isEmpty());
        QVERIFY(mock->count("GET", "/api/libraries") > libs);           // the library was fetched again
        QVERIFY(mock->count("GET", "/api/libraries/") > items);
        QVERIFY(mock->count("GET", "/api/me") > me);                    // and the progress pulled
        QVERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);        // and the queue pushed
        QVERIFY(!st()->get(kLibBook).dirty);
        QVERIFY(changed.count() >= 2);
        QVERIFY(core->library()->totalCount() > 0);
    }

    void aPullTheCoreMakesOnItsOwnCountsAsTheLastSync()
    {
        // Settings used to say "Not synced since the app started" until the first manual pass although the core pulls the
        // progress at start and on reconnect.
        SyncNow *sn = core->syncNow();
        QSignalSpy pulled(core->client(), &AbsClient::progressPulled);
        QSignalSpy changed(sn, &SyncNow::changed);
        const qint64 before = QDateTime::currentMSecsSinceEpoch();
        core->catchUp("test");
        QTRY_VERIFY(pulled.count() >= 1);
        QTRY_VERIFY(sn->lastSyncedMs() >= before);
        QCOMPARE(sn->state(), QStringLiteral("idle"));   // no pass of the user's was running
        QVERIFY(changed.count() >= 1);
    }

    void syncNowReportsAnErrorAndCanBeRetried()
    {
        SyncNow *sn = core->syncNow();
        mock->forceStatus = 500;
        sn->syncNow();
        QTRY_COMPARE_WITH_TIMEOUT(sn->state(), QStringLiteral("error"), 10000);
        QVERIFY(!sn->error().isEmpty());
        QCOMPARE(sn->lastSyncedMs(), qint64(0));
        mock->forceStatus = 0;
        sn->syncNow();   // Retry
        QCOMPARE(sn->state(), QStringLiteral("syncing"));
        QTRY_COMPARE_WITH_TIMEOUT(sn->state(), QStringLiteral("synced"), 10000);
        QVERIFY(sn->error().isEmpty());
    }

    // ---- S1: every queue and cache belongs to one account
    int writes() const   // requests that change something on the server (no GET, no login)
    {
        int n = 0;
        for (const SeenRequest &r : mock->seen)
            if (r.method != "GET" && !r.path.startsWith("/login") && !r.path.startsWith("/auth")) ++n;
        return n;
    }
    void queueSomethingOffline()
    {
        mock->forceStatus = 503;                                     // the server is unreachable
        core->library()->markFinished(kLibBook, true);
        st()->record(kLibBook, 4321, 10000, QDateTime::currentMSecsSinceEpoch(), 30);
        EbookPosition e;
        e.id = kLibBook; e.cfi = "epubcfi(/6/8)"; e.fraction = 0.3; e.savedAt = QDateTime::currentMSecsSinceEpoch();
        core->ebookPositions()->put(e);
        QTRY_VERIFY(!core->finishedMarks()->dirtyIds().isEmpty());
        QVERIFY(!st()->dirtyIds().isEmpty());
        QTest::qWait(300);                                           // retries of the failed attempts have come and gone; the server stays down
    }
    void signOutAndInAs(const QString &user)
    {
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        mock->forceStatus = 0;
        core->session()->login(mock->url().toString(), user, QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core->session()->loggedIn(), qPrintable(core->session()->error()));
        QTRY_VERIFY(core->library()->totalCount() > 0);
    }

    void aQueueOfOneAccountIsNeverUploadedForAnother()
    {
        queueSomethingOffline();
        const QString catalog = core->catalogPath();
        mock->seen.clear();
        signOutAndInAs("bob");
        core->noteNetworkRegained();
        core->syncPendingEbookPositions();
        core->audioSync()->syncAll();
        QTest::qWait(600);                                            // every trigger has had its chance
        QCOMPARE(writes(), 0);                                        // nothing of alice's reached bob's account
        QCOMPARE(mock->count("POST", "/api/session/"), 0);
        QVERIFY(st()->dirtyIds().isEmpty());
        QVERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        QVERIFY(core->ebookPositions()->dirtyIds().isEmpty());
        QVERIFY(core->accountOwner().startsWith("bob@"));
        // alice's files are held beside the live ones, not deleted
        QVERIFY(QFile::exists(QDir(dir.filePath("data")).filePath("accounts")));
        QVERIFY(QFileInfo(catalog).exists());                         // bob's own catalog, written after his refresh
    }

    void heldQueuesOfOtherAccountsAreCountedAndLabelled()
    {
        queueSomethingOffline();
        signOutAndInAs("bob");
        core->syncNow()->refreshPending();
        const QVariantList held = core->syncNow()->heldQueues();
        QCOMPARE(held.size(), 1);
        QVERIFY(held[0].toMap().value("label").toString().startsWith("alice@"));
        QCOMPARE(held[0].toMap().value("count").toInt(), 3);          // a position, a finished mark and an ebook position
        // an older build left no label: the UI says "another account"
        const QDir acc(QDir(dir.filePath("data")).filePath("accounts"));
        for (const QString &d : acc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) QFile::remove(acc.filePath(d + "/label.txt"));
        core->syncNow()->refreshPending();
        QCOMPARE(core->syncNow()->heldQueues().size(), 1);
        QVERIFY(core->syncNow()->heldQueues()[0].toMap().value("label").toString().isEmpty());
        signOutAndInAs("alice");                                      // alice is back: nothing is held for her any more
        core->syncNow()->refreshPending();
        QVERIFY(core->syncNow()->heldQueues().isEmpty());
    }

    void theSameAccountSigningBackInGetsItsQueueSent()
    {
        queueSomethingOffline();
        mock->seen.clear();
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        QVERIFY(st()->dirtyIds().isEmpty());                          // held on disk while signed out, not live
        QVERIFY(core->finishedMarks()->dirtyIds().isEmpty());
        mock->forceStatus = 0;
        core->session()->login(mock->url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core->session()->loggedIn());
        QTRY_VERIFY_WITH_TIMEOUT(core->finishedMarks()->dirtyIds().isEmpty(), 10000);   // the mark went out
        QTRY_VERIFY_WITH_TIMEOUT(st()->dirtyIds().isEmpty() || mock->count("PATCH", "/api/me/progress/") >= 2, 10000);
        QVERIFY(mock->count("PATCH", "/api/me/progress/") >= 1);
    }

    void aSwitchAndBackKeepsEachAccountsQueueSeparate()
    {
        queueSomethingOffline();
        signOutAndInAs("bob");
        st()->record(kPlayBook, 55, 900, QDateTime::currentMSecsSinceEpoch());   // bob's own queue
        signOutAndInAs("alice");
        QVERIFY(!st()->has(kPlayBook));                               // bob's entry is not alice's
        QVERIFY(core->accountOwner().startsWith("alice@"));
    }

    void cachesOfTheOldAccountAreGoneAtOnceAfterSignOut()
    {
        QVERIFY(QFile::exists(core->catalogPath()) || core->catalog()->saveNow());
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        QCOMPARE(core->library()->totalCount(), 0);
        QVERIFY(!QFile::exists(core->catalogPath()));
        QVERIFY(!QFile::exists(core->snapshotPath()));
        QCOMPARE(core->catalog()->libraries()->rowCount(), 0);
    }

    void filesWithoutAnOwnerBelongToTheAccountSignedInAtFirstLoad()
    {
        queueSomethingOffline();
        const QString data = dir.filePath("data");
        delete core;
        core = nullptr;
        QFile::remove(QDir(data).filePath("accounts/owner.txt"));      // what a build before this change left
        for (const char *who : {"alice", "bob"}) {
            auto *ss = new QSettings(dir.filePath("session.ini"), QSettings::IniFormat, this);
            ss->setValue("server/username", who);
            ss->sync();
            CoreOptions o;
            abptest::FakeOutput fo;
            o.output = &fo;
            o.tokenStore = &store;
            o.settings = new QSettings(dir.filePath("app.ini"), QSettings::IniFormat, this);
            o.sessionSettings = ss;
            o.downloadsDir = data;
            o.coversDir = dir.filePath("covers");
            o.mediaSession = false;
            o.watchNetwork = false;
            OrielCore c(o);
            if (QByteArray(who) == "alice") {
                QVERIFY(c.accountOwner().startsWith("alice@"));
                QVERIFY(!c.audioSync()->store()->dirtyIds().isEmpty());   // adopted, kept
            } else {
                QVERIFY(c.accountOwner().startsWith("bob@"));             // another account on the next start: held aside
                QVERIFY(c.audioSync()->store()->dirtyIds().isEmpty());
                QVERIFY(c.finishedMarks()->dirtyIds().isEmpty());
            }
        }
    }

    // ---- R2-2: the count is the unsent entries only
    void pendingCountOnlyCountsUnsentEntries()
    {
        EbookPosition e;
        e.id = kLibBook; e.cfi = "epubcfi(/6/8)"; e.fraction = 0.3; e.savedAt = QDateTime::currentMSecsSinceEpoch();
        core->ebookPositions()->put(e);
        core->ebookPositions()->markSynced(kLibBook, e.cfi);      // accepted: kept as a baseline only
        FinishedMark m;
        m.id = "x"; m.audioId = "x"; m.owed = {"x"}; m.finished = true; m.dirty = true;
        core->finishedMarks()->put(m);
        core->finishedMarks()->delivered("x", "x", QDateTime::currentMSecsSinceEpoch());
        QVERIFY(core->finishedMarks()->size() >= 1 && core->ebookPositions()->size() == 1);
        core->syncNow()->refreshPending();
        QCOMPARE(core->syncNow()->pendingCount(), 0);
    }

    // ---- R2-3: downloads, lastplayed.json, annotations and offline positions follow the account
    void downloadsAreHeldPerAccount()
    {
        const QString data = dir.filePath("data");
        QDir().mkpath(data + "/books/dl1");
        QFile t(data + "/books/dl1/track-000-1.mp3");
        QVERIFY(t.open(QIODevice::WriteOnly));
        t.write("abcd");
        t.close();
        QFile ix(data + "/index.json");
        QVERIFY(ix.open(QIODevice::WriteOnly));
        ix.write("{\"version\":1,\"books\":[{\"id\":\"dl1\",\"title\":\"T\",\"author\":\"A\",\"state\":\"done\",\"tracks\":[{\"index\":1,\"mime\":\"audio/mpeg\",\"fileName\":\"track-000-1.mp3\",\"url\":\"http://x/a.mp3\",\"sizeBytes\":4,\"durationSec\":10,\"startOffsetSec\":0}]}]}");
        ix.close();
        QFile lp(data + "/lastplayed.json");
        QVERIFY(lp.open(QIODevice::WriteOnly));
        lp.write("{\"bookId\":\"dl1\"}");
        lp.close();
        core->settings()->setValue("offline/position/dl1", 12.5);
        signOutAndInAs("bob");
        QVERIFY(!core->downloadManager()->isDownloaded("dl1"));          // bob does not see alice's books
        QVERIFY(!core->downloadManager()->info("dl1").valid);
        QVERIFY(!QFile::exists(data + "/index.json"));
        QVERIFY(!QFileInfo::exists(data + "/books"));
        QVERIFY(!QFile::exists(data + "/lastplayed.json"));
        QVERIFY(!core->settings()->contains("offline/position/dl1"));
        signOutAndInAs("alice");
        QVERIFY(core->downloadManager()->isDownloaded("dl1"));           // alice gets them back
        QVERIFY(QFile::exists(data + "/lastplayed.json"));
        QCOMPARE(core->settings()->value("offline/position/dl1").toDouble(), 12.5);
    }

    // ---- R2-22: a crash between moving the files and writing owner.txt is finished at the next start
    void aInterruptedAccountChangeIsFinishedAtStart()
    {
        queueSomethingOffline();
        const QString aliceKey = core->accountOwner();
        const QString data = dir.filePath("data");
        delete core;
        core = nullptr;
        auto tag = [](const QString &k) { return QString::fromLatin1(QCryptographicHash::hash(k.toUtf8(), QCryptographicHash::Sha1).toHex().left(16)); };
        const QString bobKey = QString(aliceKey).replace("alice", "bob");
        // as if the move had not begun: alice's files in place, owner.txt still alice, marker says alice -> bob
        QFile mk(data + "/accounts/transition.json");
        QVERIFY(mk.open(QIODevice::WriteOnly));
        mk.write(QJsonDocument(QJsonObject{{"from", aliceKey}, {"to", bobKey}, {"phase", "stash"}}).toJson());
        mk.close();
        auto *ss = new QSettings(dir.filePath("session.ini"), QSettings::IniFormat, this);
        ss->setValue("server/username", "bob");
        ss->sync();
        CoreOptions o;
        abptest::FakeOutput fo;
        o.output = &fo;
        o.tokenStore = &store;
        o.settings = new QSettings(dir.filePath("app.ini"), QSettings::IniFormat, this);
        o.sessionSettings = ss;
        o.downloadsDir = data;
        o.coversDir = dir.filePath("covers");
        o.mediaSession = false;
        o.watchNetwork = false;
        OrielCore c(o);
        QVERIFY(c.accountOwner().startsWith("bob@"));
        QVERIFY(c.audioSync()->store()->dirtyIds().isEmpty());
        QVERIFY(QFile::exists(data + "/accounts/" + tag(aliceKey) + "/audio-positions.json"));   // filed under alice, not bob
        QVERIFY(!QFile::exists(data + "/accounts/transition.json"));
    }

    void syncNowWhileSignedOutIsAnError()
    {
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        core->syncNow()->syncNow();
        QCOMPARE(core->syncNow()->state(), QStringLiteral("error"));
    }

    // ---- round 3, playback (R3P-3 ... R3P-19)
    int firstIndex(const QByteArray &method, const QByteArray &prefix, int from = 0) const
    {
        for (int i = from; i < mock->seen.size(); ++i)
            if (mock->seen.at(i).method == method && mock->seen.at(i).path.startsWith(prefix)) return i;
        return -1;
    }
    int lastIndex(const QByteArray &method, const QByteArray &prefix) const
    {
        for (int i = mock->seen.size() - 1; i >= 0; --i)
            if (mock->seen.at(i).method == method && mock->seen.at(i).path.startsWith(prefix)) return i;
        return -1;
    }
    void loadPlayBookPaused()
    {
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        QVERIFY(!core->player()->playing());
    }

    // R3P-3: the retention counts from the device clock, not from the server's last-update stamp
    void anAdoptedPositionOfAnOldBookSurvivesTheRetentionAtTheNextStart()
    {
        const qint64 hundredDays = 100LL * 24 * 3600 * 1000;
        core->applyRemoteProgress(kLibBook, prog(18720, serverNow() - hundredDays), "socket", "Pixel");
        QCOMPARE(st()->get(kLibBook).positionSec, 18720.0);
        QVERIFY(st()->get(kLibBook).savedAt < QDateTime::currentMSecsSinceEpoch() - hundredDays + 60000);   // recency stays the server's
        st()->reload();   // what the next start does: read the file, prune what is old
        QVERIFY(st()->has(kLibBook));
        QCOMPARE(st()->get(kLibBook).positionSec, 18720.0);
    }

    void anEntryNobodyTouchedForNinetyDaysIsStillPruned()
    {
        st()->adopt(kLibBook, 700, 1, 1, true);   // recency and device time both ancient
        st()->reload();
        QVERIFY(!st()->has(kLibBook));
    }

    // R3P-4: the queue's own fetch decides for the server: the loaded, paused book follows
    void theQueueDecidingForTheServerMovesTheLoadedPausedBook()
    {
        loadPlayBookPaused();
        mock->forceStatus = 503;
        core->player()->seek(2000);
        QTRY_VERIFY(st()->get(kPlayBook).dirty);
        mock->forceStatus = 0;
        mock->ebookProgress = QJsonObject{{"id", "mp"}, {"currentTime", 3000.0}, {"duration", 8400.75}, {"lastUpdate", double(serverNow() + 60000)}};
        core->noteNetworkRegained();
        QTRY_COMPARE(core->player()->positionSec(), 3000.0);
        QCOMPARE(st()->get(kPlayBook).positionSec, 3000.0);
    }

    // R3P-5: our own sync, echoed by the server's realtime event, is not another device
    void ourOwnSessionsEchoIsNeverAdopted()
    {
        loadPlayBookPaused();
        core->player()->seek(1000);
        core->player()->seek(1200);
        BookProgress echo = prog(1000, serverNow());
        echo.sessionId = QStringLiteral("play_fixture_1");   // the session the mock's /play opened
        emit core->realtime()->progressUpdated(kPlayBook, echo, QStringLiteral("Oriel on this phone"));
        QCOMPARE(core->player()->positionSec(), 1200.0);
        QVERIFY(!core->player()->notice().startsWith("Position updated"));
        BookProgress other = prog(5000, serverNow() + 1000);
        other.sessionId = QStringLiteral("some-other-device-session");
        emit core->realtime()->progressUpdated(kPlayBook, other, QStringLiteral("Pixel"));
        QCOMPARE(core->player()->positionSec(), 5000.0);
    }

    // R3P-5: an acknowledgement belongs to the position it was sent with, not to the newest one
    void anAcknowledgementDoesNotMakeALaterFailedMoveLookSynced()
    {
        loadPlayBookPaused();
        mock->replyDelayMs = 250;
        core->player()->seek(1000);
        QTRY_VERIFY(mock->count("POST", "/api/session/play_fixture_1/sync") >= 1);
        mock->failOnce["/api/session/"] = 503;
        core->player()->seek(1200);
        QTRY_VERIFY(st()->get(kPlayBook).dirty);                       // the second one did not land
        QTRY_COMPARE_WITH_TIMEOUT(st()->get(kPlayBook).baseSec, 1000.0, 5000);   // the first one did: that is the baseline
        QCOMPARE(st()->get(kPlayBook).positionSec, 1200.0);
        QVERIFY(st()->get(kPlayBook).dirty);
        mock->replyDelayMs = 0;
        mock->ebookProgress = QJsonObject{{"id", "mp"}, {"currentTime", 1000.0}, {"duration", 8400.75}, {"lastUpdate", double(serverNow() - 5000)}};
        core->audioSync()->syncAll();
        QTRY_COMPARE(mock->ebookProgress.value("currentTime").toDouble(), 1200.0);   // uploaded, not discarded as "only the server moved"
    }

    // R3P-6: /play waits for the upload that is already running
    void aBookWhoseQueuedPositionIsBeingUploadedIsNotPlayedBeforeTheUpload()
    {
        st()->noteServerValue(kPlayBook, 0);
        st()->record(kPlayBook, 2000, 8400.75, QDateTime::currentMSecsSinceEpoch());
        mock->seen.clear();
        mock->replyDelayMs = 150;
        core->audioSync()->syncAll();
        core->player()->loadBook(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const int play = firstIndex("POST", "/api/items/li_fixture_threefile/play");
        const int up = std::max(lastIndex("PATCH", "/api/me/progress/"), lastIndex("POST", "/api/session/local"));
        QVERIFY2(up >= 0 && play >= 0, "both requests were sent");
        QVERIFY2(play > up, "the upload came first");
    }

    // R3P-7: the final close of a signed-out account, failing late, is not recorded for the next account
    void aLateFailingCloseOfTheOldAccountNeverReachesTheNextOne()
    {
        loadPlayBookPaused();
        core->player()->seek(1500);
        QTRY_VERIFY(mock->count("POST", "/api/session/play_fixture_1/sync") >= 1);
        mock->seen.clear();
        mock->replyDelayMs = 400;
        mock->failOnce["/api/session/"] = 503;
        core->session()->logout();
        mock->replyDelayMs = 0;
        QTRY_VERIFY(!core->session()->loggedIn());
        core->session()->login(mock->url().toString(), "bob", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core->session()->loggedIn(), qPrintable(core->session()->error()));
        QTest::qWait(900);                                             // the close has failed by now
        QVERIFY(core->accountOwner().startsWith("bob@"));
        QVERIFY(!st()->has(kPlayBook));                                // bob's queue holds nothing of alice's
        QCOMPARE(mock->count("PATCH", "/api/me/progress/"), 0);
        QCOMPARE(mock->count("POST", "/api/session/local"), 0);
        // her position waits under her own account
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        core->session()->login(mock->url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY(core->session()->loggedIn());
        QVERIFY(st()->has(kPlayBook));
        QCOMPARE(st()->get(kPlayBook).positionSec, 1500.0);
    }

    // R3P-10: marking the loaded book finished closes its session first, so no old position follows the mark
    void markingTheLoadedBookFinishedDoesNotLetTheSessionReportTheOldPosition()
    {
        QVector<BookSummary> all = core->library()->allBooks();
        BookSummary b;
        b.bookId = kPlayBook; b.title = "Fixture"; b.author = "A"; b.durationSec = 8400.75; b.hasAudio = true;
        all.push_back(b);
        core->library()->setBooks(all);
        loadPlayBookPaused();
        core->player()->seek(4200);
        mock->seen.clear();
        core->library()->markFinished(kPlayBook, true);
        QTRY_VERIFY(!core->player()->hasBook());
        QTRY_VERIFY(mock->count("PATCH", QByteArray("/api/me/progress/") + kPlayBook) >= 1);
        QTRY_VERIFY(mock->count("POST", "/api/session/play_fixture_1/close") >= 1);
        QTest::qWait(300);
        const int mark = lastIndex("PATCH", QByteArray("/api/me/progress/") + kPlayBook);
        const int close = lastIndex("POST", "/api/session/play_fixture_1/close");
        QVERIFY2(close < mark || mock->seen.at(close).json().value("currentTime").toDouble() >= 8400.0, "no old position after the mark");
        QCOMPARE(mock->seen.at(mark).json().value("isFinished").toBool(), true);
    }

    // R3P-10: the mark is sent after the close is answered, not merely after it was issued: a server that handles the close late
    // (a slow worker, a second connection) must not receive the mark first and the old position after it
    void theMarkOfTheLoadedBookWaitsForTheCloseToBeAnswered()
    {
        QVector<BookSummary> all = core->library()->allBooks();
        BookSummary b;
        b.bookId = kPlayBook; b.title = "Fixture"; b.author = "A"; b.durationSec = 8400.75; b.hasAudio = true;
        all.push_back(b);
        core->library()->setBooks(all);
        loadPlayBookPaused();
        core->player()->seek(4200);
        mock->seen.clear();
        mock->holdMs["/close"] = 300;
        core->library()->markFinished(kPlayBook, true);
        QTRY_VERIFY_WITH_TIMEOUT(mock->count("PATCH", QByteArray("/api/me/progress/") + kPlayBook) >= 1, 5000);
        QVERIFY2(mock->count("POST", "/api/session/play_fixture_1/close") >= 1, "the close reached the server before the mark");
        QVERIFY(lastIndex("POST", "/api/session/play_fixture_1/close") < lastIndex("PATCH", QByteArray("/api/me/progress/") + kPlayBook));
        mock->holdMs.clear();
    }

    // R3P-16: the listening time of an online session that lost the server is on disk, not only in memory
    void listeningTimeOfAnOnlineSessionThatLostTheServerIsQueuedOnDisk()
    {
        loadPlayBookPaused();
        core->player()->play();
        QVERIFY(core->player()->playing());
        QTest::qWait(1200);                                            // some listening time to lose
        mock->forceStatus = 503;
        core->player()->seek(600);                                    // a sync that fails (the position is queued)
        QTRY_VERIFY(st()->get(kPlayBook).dirty);
        core->player()->pause();
        QTRY_VERIFY(st()->get(kPlayBook).positionSec > 0);
        core->player()->stop();                                        // closed while the server is still away
        QTRY_VERIFY(!core->player()->hasBook());
        QTest::qWait(200);
        st()->reload();                                                // what a restart sees
        QVERIFY(st()->has(kPlayBook));
        QVERIFY(st()->get(kPlayBook).dirty);
        QCOMPARE(st()->get(kPlayBook).positionSec, 600.0);
        QVERIFY(st()->get(kPlayBook).listenedDirty);                   // the listening time is queued too, not carried in memory
        QVERIFY(st()->get(kPlayBook).listenedSec > 0);
    }

    // R3P-19: a failed move never deletes what is in the destination
    void aFailedStashLeavesTheOldAccountsFilesAlone()
    {
        const QString data = dir.filePath("data");
        queueSomethingOffline();
        QVERIFY(!st()->dirtyIds().isEmpty());
        const QString books = QDir(data).filePath("books");
        QDir().mkpath(books + "/some-book");
        QFile f(books + "/some-book/a.m4b");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("audio");
        f.close();
        // bob's held downloads folder is in the way (non-empty) of the old account's `books` going into accounts/<alice>/books
        const QString tag = QCryptographicHash::hash(core->accountOwner().toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
        QDir().mkpath(data + "/accounts/" + tag + "/books/blocker");
        core->session()->logout();
        QTRY_VERIFY(!core->session()->loggedIn());
        QVERIFY(QFile::exists(books + "/some-book/a.m4b"));            // alice's download was not deleted
        QVERIFY(QFile::exists(data + "/accounts/" + tag + "/books/blocker"));
    }

    void extraHeadersReachHttpAndSurviveInTheSettings()
    {
        core->setExtraHeaders(QStringLiteral("CF-Access-Client-Id: abc\nCF-Access-Client-Secret: def"));
        mock->seen.clear();
        core->catchUp("test");
        QTRY_VERIFY(mock->count("GET", "/api/me") >= 1);
        for (const SeenRequest &r : std::as_const(mock->seen)) {
            QCOMPARE(r.headers.value("cf-access-client-id"), QByteArray("abc"));
            QCOMPARE(r.headers.value("cf-access-client-secret"), QByteArray("def"));
        }
        QCOMPARE(core->settings()->value("network/extraHeaders").toString(), QStringLiteral("CF-Access-Client-Id: abc\nCF-Access-Client-Secret: def"));
        core->setExtraHeaders({});
        QVERIFY(core->client()->extraHeaders().isEmpty());
        QVERIFY(!core->settings()->contains("network/extraHeaders"));
    }
};

QTEST_GUILESS_MAIN(TstCoreSync)
#include "tst_core_sync.moc"
