// SPDX-License-Identifier: MIT
// Continue between listening and reading in OrielCore: which format moved last (server rows through the baseline rule, listening
// that really played), an audio position adopted from the reading side that is never reported until somebody listens from it,
// Undo, the setting. The conversion of positions is the reader's (tests/reader/tst_continue.cpp).
#include "audio_sync.h"
#include "fakes.h"
#include "mock_server.h"
#include "cross_format_service.h"
#include "audio/platform/mediasession.h"
#include "oriel_core.h"
#include <QSettings>
#include <QSignalSpy>
#include <QTimer>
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
constexpr const char *kPlayBook = "li_fixture_threefile";                   // what the mock's /play answers with (starts at 4200.5)
constexpr const char *kEbook = "ebk-companion";
constexpr const char *kCfiA = "epubcfi(/6/10!/4/2/1:5)";
constexpr const char *kCfiB = "epubcfi(/6/14!/4/2/1:9)";
constexpr qint64 kMin = 60 * 1000;

// What the OS hands the core: the media session whose buttons we press.
struct PressSession : IPlatformMediaSession {
    bool start() override { return true; }
    void updateMetadata(const MediaMetadata &) override {}
    void updatePlayback(PlaybackStatus, double) override {}
    void updatePosition(double) override {}
    void notifySeeked(double) override {}
    void setCapabilities(bool, bool) override {}
};
}

class TstCoreContinue : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MemoryStore store;
    MockAbs *mock = nullptr;
    abptest::FakeOutput *out = nullptr;
    OrielCore *core = nullptr;
    PressSession *press = nullptr;
    QStringList asked;                                   // conversions the core asked its "UI" for: tag|book|cfi
    QString answerTag;
    // A UI that answers (or not) the core's question; `reply` false: it never does
    void installConverter(bool reply, bool ok, double sec, const QString &chapter = QStringLiteral("Chapter 7"))
    {
        cross()->setConverter([this, reply, ok, sec, chapter](const QString &tag, const QString &id, const QString &cfi) {
            asked << tag + "|" + id + "|" + cfi;
            answerTag = tag;
            if (reply) QTimer::singleShot(20, core, [this, tag, ok, sec, chapter] { cross()->convertAnswer(tag, ok, sec, chapter); });
            return true;
        });
    }
    void readingIsNewer()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(4200.5, serverNow() - 120 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin), "pull", {}, true);
    }

    qint64 serverNow() const { return QDateTime::currentMSecsSinceEpoch() + core->client()->skewMs(); }
    static BookProgress audioRow(double sec, qint64 lastUpdate)
    {
        BookProgress p;
        p.currentSec = sec; p.progress = sec / 10000; p.lastUpdate = lastUpdate; p.id = "mpA";
        return p;
    }
    static BookProgress ebookRow(const QString &cfi, qint64 lastUpdate)
    {
        BookProgress p;
        p.ebookLocation = cfi; p.ebookProgress = 0.3; p.lastUpdate = lastUpdate; p.id = "mpE";
        return p;
    }
    // the merged title: an audiobook (the one the mock plays) and the ebook item that is the same title
    void mergeTitle()
    {
        QVector<BookSummary> all = core->library()->allBooks();
        BookSummary b;
        b.bookId = kPlayBook; b.title = "Fixture"; b.author = "A"; b.durationSec = 10000; b.hasAudio = true;
        b.ebookItemId = kEbook; b.ebookFormat = "epub";
        all.push_back(b);
        core->library()->setBooks(all);
    }
    CrossFormatService *cross() const { return core->cross(); }
    int sessionPosts() const
    {
        int n = 0;
        for (const SeenRequest &r : mock->seen) n += r.method == "POST" && r.path.startsWith("/api/session/") && (r.path.endsWith("/sync") || r.path.endsWith("/close"));
        return n;
    }
    double lastReportedPosition() const
    {
        for (int i = mock->seen.size() - 1; i >= 0; --i) {
            const SeenRequest &r = mock->seen.at(i);
            if (r.method == "POST" && r.path.startsWith("/api/session/") && (r.path.endsWith("/sync") || r.path.endsWith("/close")))
                return r.json().value("currentTime").toDouble(-1);
        }
        return -1;
    }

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
        o.mediaSession = true;
        press = new PressSession;
        o.mediaSessionImpl = press;
        o.player.tickIntervalMs = 0;
        o.player.autoPlayOnLoad = false;
        o.watchNetwork = false;
        core = new OrielCore(o, this);
        core->session()->login(mock->url().toString(), "alice", QString::fromLatin1(MockAbs::kPassword));
        QTRY_VERIFY2(core->session()->loggedIn(), qPrintable(core->session()->error()));
        QTRY_VERIFY(core->library()->totalCount() > 0);
        mergeTitle();
    }
    void cleanup()
    {
        delete core;
        delete out;
        delete mock;
        core = nullptr;
        press = nullptr;
        asked.clear();
        QDir(dir.path()).removeRecursively();
        QDir().mkpath(dir.path());
        store.tokens.clear();
    }

    // ---------------------------------------------------------------- which format moved last
    void readingNewerThanListeningWins()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(4200.5, serverNow() - 120 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin), "pull", {}, true);
        const CrossResult r = cross()->resolveNow(kPlayBook);
        QCOMPARE(r.winner, Format::Ebook);
        QVERIFY(r.convert);
        QCOMPARE(r.ebookLocation, QString(kCfiA));
        QCOMPARE(r.audioSec, 4200.5);
        QVERIFY(r.marginMs > 100 * kMin);
    }
    void listeningNewerThanReadingWins()
    {
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 300 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow() - 2 * kMin), "socket", "Pixel");
        const CrossResult r = cross()->resolveNow(kPlayBook);
        QCOMPARE(r.winner, Format::Audio);
        QVERIFY(r.convert);
        QCOMPARE(r.audioSec, 5000.0);
    }
    void anUnrelatedBumpOfTheOtherRowDoesNotWin()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow() - 2 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 300 * kMin), "pull", {}, true);
        // another device's sync touched the ebook row (newer lastUpdate) without moving the place
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow()), "socket", "Browser");
        QCOMPARE(cross()->resolveNow(kPlayBook).winner, Format::Audio);
        // a real page turn does
        core->applyRemoteProgress(kEbook, ebookRow(kCfiB, serverNow() + kMin), "socket", "Browser");
        QCOMPARE(cross()->resolveNow(kPlayBook).winner, Format::Ebook);
    }
    void notMergedOrSwitchedOffMeansNothingMoves()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow() - 2 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 300 * kMin), "pull", {}, true);
        QVERIFY(cross()->resolveNow(kPlayBook).convert);
        QSignalSpy changed(cross(), &CrossFormatService::enabledChanged);
        cross()->setEnabled(false);
        QCOMPARE(changed.count(), 1);
        QVERIFY(!cross()->resolveNow(kPlayBook).convert);
        QCOMPARE(cross()->resolveNow(kPlayBook).reason, QString("disabled"));
        QVERIFY(!core->settings()->value("sync/continueBetweenFormats").toBool());
        cross()->setEnabled(true);
        QCOMPARE(cross()->resolveNow("no-such-book").reason, QString("not-merged"));
    }
    void resolveAnswersWithTheTag()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow()), "pull", {}, true);
        QSignalSpy got(cross(), &CrossFormatService::resolved);
        cross()->resolve(kPlayBook, "read:1");
        QCOMPARE(got.count(), 1);
        QCOMPARE(got.at(0).at(0).toString(), QString("read:1"));
        const QVariantMap m = got.at(0).at(1).toMap();
        QCOMPARE(m.value("winner").toString(), QString("audio"));
        QCOMPARE(m.value("audioSec").toDouble(), 5000.0);
    }

    // ---------------------------------------------------------------- Listen: the audio adopts the reading position silently
    void anAdoptedAudioPositionIsNeverReportedUntilSomeoneListens()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(4200.5, serverNow() - 120 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin), "pull", {}, true);
        const qint64 audioMoved = cross()->store()->get(kPlayBook).audioMovedAt;
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        QCOMPARE(core->player()->positionSec(), 4200.5);
        QVERIFY(core->player()->adoptPosition(1234));
        QCOMPARE(core->player()->positionSec(), 1234.0);
        QVERIFY(core->player()->positionAdopted());
        core->player()->pause();                        // nothing to pause: not an event
        QTest::qWait(250);
        QCOMPARE(sessionPosts(), 0);
        QCOMPARE(cross()->store()->get(kPlayBook).audioMovedAt, audioMoved);   // the audio does not look newer
        QVERIFY(cross()->resolveNow(kPlayBook).convert);
        mock->replyDelayMs = 300;                       // the close is on the wire before the server's answer: the slow-runner order, made certain
        core->player()->stop();                         // closing the session reports what the server holds, not the adoption
        QTRY_COMPARE(sessionPosts(), 1);
        QCOMPARE(lastReportedPosition(), 4200.5);
        QCOMPARE(mock->count("PATCH", "/api/me/progress/"), 0);
        // The close is written ahead as owed and marked uploaded when the server answers (R3P-7), so the mock having seen
        // the POST does not yet mean the answer arrived. What matters is that it ends clean, not that it is clean at once.
        QTRY_VERIFY(!core->audioSync()->store()->get(kPlayBook).dirty);
    }
    void listeningFromTheAdoptedPositionReportsItAndMakesTheAudioTheNewest()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(4200.5, serverNow() - 120 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin), "pull", {}, true);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        QVERIFY(core->player()->adoptPosition(1234));
        core->player()->play();
        QVERIFY(!core->player()->positionAdopted());
        core->player()->pause();
        QTRY_COMPARE(sessionPosts(), 1);
        QVERIFY(qAbs(lastReportedPosition() - 1234.0) < 5);
        QCOMPARE(cross()->resolveNow(kPlayBook).winner, Format::Audio);   // listened from the reading place: now the audio is the truth
    }
    void aPlayingBookIsNeverMoved()
    {
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->player()->play();
        QVERIFY(core->player()->playing());
        const double before = core->player()->positionSec();
        QVERIFY(!core->player()->adoptPosition(before + 500));
        QCOMPARE(core->player()->positionSec(), before);
    }
    void undoPutsTheOwnPositionBackWithoutATrace()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(4200.5, serverNow() - 120 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin), "pull", {}, true);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        QVERIFY(core->player()->adoptPosition(1234));
        core->player()->undoAdoption(own);
        QCOMPARE(core->player()->positionSec(), own);
        QVERIFY(!core->player()->positionAdopted());
        QTest::qWait(250);
        QCOMPARE(sessionPosts(), 0);
        cross()->decline(kPlayBook, "ebook");
        QVERIFY(!cross()->resolveNow(kPlayBook).convert);                 // not offered again ...
        QCOMPARE(cross()->resolveNow(kPlayBook).reason, QString("declined"));
        core->applyRemoteProgress(kEbook, ebookRow(kCfiB, serverNow()), "socket", "Browser");   // ... until the reading moves again
        QVERIFY(cross()->resolveNow(kPlayBook).convert);
        core->player()->stop();
        QTRY_COMPARE(sessionPosts(), 1);
        QCOMPARE(lastReportedPosition(), own);
    }
    void undoAfterListeningIsARealSeek()
    {
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        QVERIFY(core->player()->adoptPosition(1234));
        core->player()->play();
        core->player()->pause();
        QTRY_COMPARE(sessionPosts(), 1);
        const int before = sessionPosts();
        core->player()->undoAdoption(own);                                // they listened from it, then changed their mind
        QCOMPARE(core->player()->positionSec(), own);
        QTRY_COMPARE(sessionPosts(), before + 1);
        QCOMPARE(lastReportedPosition(), own);
    }

    // ---------------------------------------------------------------- the Play buttons with no UI in the loop (notification, headset, car)
    void playButtonResumesFromTheReadingPositionSilently()
    {
        readingIsNewer();
        installConverter(true, true, 1234.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        QSignalSpy notices(core->player(), &PlayerController::noticeChanged);
        emit press->playRequested();
        QTRY_VERIFY(core->player()->playing());
        QCOMPARE(asked.size(), 1);
        QVERIFY(asked.first().endsWith(QString("|%1|%2").arg(kPlayBook, kCfiA)));
        QVERIFY(qAbs(core->player()->positionSec() - 1234.0) < 2);
        QCOMPARE(notices.count(), 0);                                   // silent: nothing to show a user who is in a car
        core->player()->pause();                                        // playing from it is a real move, reported like any
        QTRY_COMPARE(sessionPosts(), 1);
        QVERIFY(qAbs(lastReportedPosition() - 1234.0) < 5);
    }
    void toggleWhilePausedResumesFromTheReadingPositionAndWhilePlayingPauses()
    {
        readingIsNewer();
        installConverter(true, true, 2222.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        emit press->toggleRequested();
        QTRY_VERIFY(core->player()->playing());
        QVERIFY(qAbs(core->player()->positionSec() - 2222.0) < 2);
        emit press->toggleRequested();                                  // pause is never intercepted
        QVERIFY(!core->player()->playing());
        QCOMPARE(asked.size(), 1);
    }
    void playButtonOnAPlayingBookNeverMovesIt()
    {
        readingIsNewer();
        installConverter(true, true, 1234.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        core->player()->play();
        const double at = core->player()->positionSec();
        emit press->playRequested();
        QTest::qWait(100);
        QCOMPARE(asked.size(), 0);
        QCOMPARE(core->player()->positionSec(), at);
    }
    void aConversionAnsweredAfterPlayStartedIsDropped()
    {
        readingIsNewer();
        installConverter(false, true, 1234.0);                          // answers only when told to
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        emit press->playRequested();
        QCOMPARE(asked.size(), 1);
        QVERIFY(!core->player()->playing());                            // waiting for the answer
        emit press->playRequested();                                    // a second press is swallowed
        QCOMPARE(asked.size(), 1);
        core->player()->play();                                         // the user pressed play on the screen meanwhile
        cross()->convertAnswer(answerTag, true, 1234.0, "x");
        QCOMPARE(core->player()->positionSec(), own);
    }
    void noAnswerFailureOrNoUiPlaysFromTheAudioPosition()
    {
        readingIsNewer();
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        // no converter at all (headless core, no UI process): as before
        emit press->playRequested();
        QVERIFY(core->player()->playing());
        QCOMPARE(core->player()->positionSec(), own);
        core->player()->pause();
        // a converter that says "gap"
        installConverter(true, false, 0);
        emit press->playRequested();
        QTRY_VERIFY(core->player()->playing());
        QCOMPARE(core->player()->positionSec(), own);
        core->player()->pause();
        // a converter that refuses (no UI connected)
        cross()->setConverter([](const QString &, const QString &, const QString &) { return false; });
        emit press->playRequested();
        QTRY_VERIFY(core->player()->playing());
        QCOMPARE(core->player()->positionSec(), own);
    }
    void aSlowConverterTimesOutAndPlaysAsBefore()
    {
        readingIsNewer();
        installConverter(false, true, 1234.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        // (the real wait is 6 s: ask the broker directly with a short one)
        bool done = false, ok = true;
        cross()->requestAudioPosition(kPlayBook, kCfiA, [&](bool o, double, const QString &) { done = true; ok = o; }, 80);
        QTRY_VERIFY(done);
        QVERIFY(!ok);
        cross()->convertAnswer(answerTag, true, 1234.0, "late");        // a late answer finds nobody
        QCOMPARE(core->player()->positionSec(), own);
    }
    void tieAudioNewerSwitchOffOrNotMergedPlayAsBefore()
    {
        installConverter(true, true, 1234.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        // within 30 s of each other: each keeps its own
        core->applyRemoteProgress(kPlayBook, audioRow(4300.0, serverNow() - 5 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 5 * kMin + 20 * 1000), "pull", {}, true);
        QVERIFY(!cross()->resolveNow(kPlayBook).convert);
        const double own = core->player()->positionSec();
        emit press->playRequested();
        QTRY_VERIFY(core->player()->playing());
        QCOMPARE(asked.size(), 0);
        QCOMPARE(core->player()->positionSec(), own);
        core->player()->pause();
        // the setting off
        core->applyRemoteProgress(kEbook, ebookRow(kCfiB, serverNow()), "socket", "Browser");
        QVERIFY(cross()->resolveNow(kPlayBook).convert);
        cross()->setEnabled(false);
        emit press->playRequested();
        QTRY_VERIFY(core->player()->playing());
        QCOMPARE(asked.size(), 0);
    }
    void playButtonAfterTheBookChangedDropsTheAnswer()
    {
        readingIsNewer();
        installConverter(false, true, 1234.0);
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        emit press->playRequested();
        QCOMPARE(asked.size(), 1);
        core->player()->stop();
        core->player()->loadBookParked(kPlayBook);
        QTRY_VERIFY(core->player()->hasBook());
        const double own = core->player()->positionSec();
        cross()->convertAnswer(answerTag, true, 1234.0, "x");
        QTest::qWait(50);
        QVERIFY(!core->player()->playing());
        QCOMPARE(core->player()->positionSec(), own);
    }

    // ---------------------------------------------------------------- Read: the audio is the newest
    void readingFromTheAudioPositionIsTheReadersBusiness()
    {
        // The reader adopts without saving (tests/reader/tst_continue.cpp). Here: turning a page afterwards is a move of the ebook.
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow() - 2 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 300 * kMin), "pull", {}, true);
        QCOMPARE(cross()->resolveNow(kPlayBook).winner, Format::Audio);
        QVERIFY(cross()->resolveNow(kPlayBook).convert);
        cross()->noteLocalEbook(kEbook, kCfiB, false);                     // the user read on from the converted place
        QCOMPARE(cross()->resolveNow(kPlayBook).winner, Format::Ebook);
        QVERIFY(cross()->resolveNow(kPlayBook).convert);                   // (the audio is moved to it when they press Listen)
    }
    void theHistorySurvivesARestart()
    {
        core->applyRemoteProgress(kPlayBook, audioRow(5000, serverNow() - 2 * kMin), "pull", {}, true);
        core->applyRemoteProgress(kEbook, ebookRow(kCfiA, serverNow() - 300 * kMin), "pull", {}, true);
        const CrossEntry e = cross()->store()->get(kPlayBook);
        CrossFormatStore again(dir.filePath("data/cross-format.json"));
        QCOMPARE(again.get(kPlayBook).audioSeen, e.audioSeen);
        QCOMPARE(again.get(kPlayBook).ebookSeen, e.ebookSeen);
    }
};

QTEST_GUILESS_MAIN(TstCoreContinue)
#include "tst_core_continue.moc"
