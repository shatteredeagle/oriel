// SPDX-License-Identifier: MIT
// QA: edge cases of PlayerController (chapters, seeking, sessions, sleep timer, very long books).
#include "fakes.h"
#include "playercontroller.h"
#include <QSignalSpy>
#include <QtTest>
#include <cmath>

using namespace abp;
using namespace abptest;

namespace {
QUrl turl(int i) { return QUrl(QStringLiteral("http://mock.invalid/a/%1.m4a").arg(i)); }

PlaybackSession base(const QString &book = QStringLiteral("b"))
{
    PlaybackSession s;
    s.sessionId = QStringLiteral("s-") + book;
    s.bookId = book;
    s.title = QStringLiteral("T");
    s.durationSec = 1500;
    s.tracks = {{0, 0, 600, turl(0), "audio/mp4"}, {1, 600, 600, turl(1), "audio/mp4"}, {2, 1200, 300, turl(2), "audio/mp4"}};
    s.chapters = {{0, "One", 0, 500}, {1, "Two", 500, 1100}, {2, "Three", 1100, 1500}};
    return s;
}
} // namespace

class TstQaPlayer : public QObject {
    Q_OBJECT
    qint64 now = 1000;
    FakeBackend *be = nullptr;
    FakeOutput *out = nullptr;
    PlayerController *pc = nullptr;

    void build()
    {
        be = new FakeBackend(this);
        out = new FakeOutput(this);
        for (int i = 0; i < 3; ++i) out->durations[turl(i)] = i == 2 ? 300000 : 600000;
        PlayerController::Options o;
        o.tickIntervalMs = 0;
        o.clock = [this] { return now; };
        pc = new PlayerController(be, out, o, this);
    }
    void load(const PlaybackSession &s)
    {
        pc->loadBook(s.bookId);
        emit be->sessionStarted(s);
    }
    void run(int seconds)
    {
        for (int i = 0; i < seconds; ++i) {
            now += 1000;
            out->advance(1000);
            pc->tick();
        }
    }
private slots:
    void init() { now = 1000; build(); }
    void cleanup() { delete pc; delete out; delete be; }

    void noChaptersGetsOneSynthetic()
    {
        auto s = base();
        s.chapters.clear();
        load(s);
        QCOMPARE(pc->chapterCount(), 1);
        QCOMPARE(pc->chapterEndSec(), 1500.0);
    }

    void zeroLengthAndDuplicateChapters()
    {
        auto s = base();
        s.chapters = {{0, "A", 0, 0}, {1, "B", 0, 100}, {2, "C", 100, 100}, {3, "D", 100, 1500}};
        s.startSec = 50;
        load(s);
        QCOMPARE(pc->chapterTitle(), QString("B"));
        QVERIFY(pc->chapterEndSec() > pc->chapterStartSec());
        pc->nextChapter();                      // must not land on a zero-length chapter and get stuck
        QVERIFY(pc->positionSec() >= 100.0);
        pc->prevChapter();
        pc->prevChapter();
        QVERIFY(pc->positionSec() >= 0.0);
    }

    void chapterStartsBeyondDuration()
    {
        auto s = base();
        s.chapters = {{0, "A", 0, 800}, {1, "B", 800, 9999}, {2, "Ghost", 5000, 6000}};
        load(s);
        pc->seek(1499);
        QCOMPARE(pc->chapterTitle(), QString("B"));
        pc->nextChapter();                      // would seek past the end; position must stay in range
        QVERIFY(pc->positionSec() <= 1500.0);
    }

    void seekNaNAndInfinity()
    {
        load(base());
        pc->seek(100);
        pc->seek(std::nan(""));
        QVERIFY2(!std::isnan(pc->positionSec()), "NaN seek poisons position");
        pc->seek(INFINITY);
        QVERIFY(pc->positionSec() <= 1500.0);
        pc->seek(-INFINITY);
        QCOMPARE(pc->positionSec(), 0.0);
    }

    void startBeyondDurationIsClamped()
    {
        auto s = base();
        s.startSec = 99999;
        load(s);
        QVERIFY(pc->positionSec() <= 1500.0);
        QCOMPARE(out->url, turl(2));
    }

    void superseededSessionIsClosed()
    {
        pc->loadBook("a");
        pc->loadBook("b");
        emit be->sessionStarted(base("a"));      // late answer for the first request
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
        QVERIFY(!pc->hasBook());
        emit be->sessionStarted(base("b"));
        QVERIFY(pc->hasBook());
    }

    void sessionArrivingAfterShutdownIsClosed()
    {
        pc->loadBook("a");
        pc->shutdown();
        emit be->sessionStarted(base("a"));
        QVERIFY(!pc->hasBook());
        QCOMPARE(be->of(BackendCall::Close).size(), 1);   // otherwise the server keeps a dangling session
    }

    void loadingSameBookTwiceDoesNotLeakSession()
    {
        pc->loadBook("a");
        pc->loadBook("a");
        auto first = base("a");
        first.sessionId = "one";
        auto second = base("a");
        second.sessionId = "two";
        emit be->sessionStarted(first);
        emit be->sessionStarted(second);
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
    }

    void listenedTimeIsWallClockNotBookTime()
    {
        load(base());
        pc->setRate(2.0);
        run(10);
        pc->pause();
        const auto syncs = be->of(BackendCall::Sync);
        QVERIFY(!syncs.isEmpty());
        double total = 0;
        for (const auto &c : syncs) total += c.listened;
        QVERIFY2(std::abs(total - 10.0) < 0.6, qPrintable(QString::number(total)));
        QVERIFY(std::abs(pc->positionSec() - 20.0) < 0.6);
    }

    void pausedTimeIsNotCredited()
    {
        load(base());
        run(5);
        pc->pause();
        be->calls.clear();
        now += 60000;                            // a minute paused
        pc->play();
        pc->pause();
        for (const auto &c : be->of(BackendCall::Sync)) QVERIFY(c.listened < 1.0);
    }

    void sleepEndOfChapterInLastChapter()
    {
        load(base());
        pc->seek(1480);
        pc->startSleepEndOfChapter();
        run(30);
        QVERIFY(!pc->playing());
    }

    void sleepTimerSurvivesBookSwitch()
    {
        load(base());
        pc->startSleep(10);
        QVERIFY(pc->sleepRemainingSec() > 0);
        pc->loadBook("c");
        emit be->sessionStarted(base("c"));
        QCOMPARE(pc->sleepRemainingSec(), 0);    // a stale timer must not pause the next book
    }

    void sleepEndOfChapterWithRateChange()
    {
        load(base());
        pc->startSleepEndOfChapter();
        const int a = pc->sleepRemainingSec();   // 500 s at 1x
        pc->setRate(2.0);
        run(1);
        QVERIFY(pc->sleepRemainingSec() < a);
        QVERIFY(pc->sleepRemainingSec() <= 250);
    }

    void seventyHourBook()
    {
        PlaybackSession s = base();
        s.tracks.clear();
        s.chapters.clear();
        const double h = 3600;
        for (int i = 0; i < 72; ++i) {
            s.tracks.push_back({i, i * h, h, turl(100 + i), "audio/mp4"});
            out->durations[turl(100 + i)] = qint64(h * 1000);
            s.chapters.push_back({i, QString("C%1").arg(i), i * h, (i + 1) * h});
        }
        s.durationSec = 72 * h;
        s.startSec = 70 * h + 123.456;
        load(s);
        QCOMPARE(out->url, turl(170));
        QCOMPARE(out->posMs, qint64(123456));
        QCOMPARE(pc->chapterIndex(), 70);
        pc->seek(72 * h);
        QCOMPARE(pc->chapterIndex(), 71);
        run(1);
        QVERIFY(pc->positionSec() <= 72 * h);
    }

    void finishedBookRestartsFromTop()
    {
        auto s = base();
        s.startSec = 1499.9;
        load(s);
        run(3);
        QVERIFY(!pc->playing());
        pc->play();
        QVERIFY(pc->positionSec() < 5);
    }

    void tracksWithIdenticalOffsetsDoNotCrash()
    {
        auto s = base();
        for (auto &t : s.tracks) t.startOffsetSec = 0;   // broken server data
        load(s);
        pc->seek(700);
        run(2);
        QVERIFY(pc->hasBook());
    }

    void closeCarriesFinalPositionAndListened()
    {
        load(base());
        run(7);
        be->calls.clear();
        pc->shutdown();
        const auto c = be->of(BackendCall::Close);
        QCOMPARE(c.size(), 1);
        QVERIFY(std::abs(c[0].current - 7.0) < 0.6);
        QVERIFY(c[0].listened >= 0);
        pc->shutdown();                                  // idempotent: no second close
        QCOMPARE(be->of(BackendCall::Close).size(), 1);
    }
};

QTEST_MAIN(TstQaPlayer)
#include "tst_player.moc"
