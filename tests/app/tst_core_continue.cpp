// SPDX-License-Identifier: MIT
// Continue between listening and reading in OrielCore: which format moved last (server rows through the baseline rule, listening
// that really played), an audio position adopted from the reading side that is never reported until somebody listens from it,
// Undo, the setting. The conversion of positions is the reader's (tests/reader/tst_continue.cpp).
#include "audio_sync.h"
#include "fakes.h"
#include "mock_server.h"
#include "cross_format_service.h"
#include "oriel_core.h"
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
constexpr const char *kPlayBook = "li_fixture_threefile";                   // what the mock's /play answers with (starts at 4200.5)
constexpr const char *kEbook = "ebk-companion";
constexpr const char *kCfiA = "epubcfi(/6/10!/4/2/1:5)";
constexpr const char *kCfiB = "epubcfi(/6/14!/4/2/1:9)";
constexpr qint64 kMin = 60 * 1000;
}

class TstCoreContinue : public QObject {
    Q_OBJECT
    QTemporaryDir dir;
    MemoryStore store;
    MockAbs *mock = nullptr;
    abptest::FakeOutput *out = nullptr;
    OrielCore *core = nullptr;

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
        o.mediaSession = false;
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
        core->player()->stop();                         // closing the session reports what the server holds, not the adoption
        QTRY_COMPARE(sessionPosts(), 1);
        QCOMPARE(lastReportedPosition(), 4200.5);
        QCOMPARE(mock->count("PATCH", "/api/me/progress/"), 0);
        QVERIFY(!core->audioSync()->store()->get(kPlayBook).dirty);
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
